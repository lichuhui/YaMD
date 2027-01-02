#include "core/layout.h"
#include "core/syntax.h"
#include "core/image_md.h"
#include "core/math.h"
#include "core/diag.h"

#include "core/font.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/model.h"
#include "core/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void lay_scale_visual(yamd_box *box, double scale);

void yamd_layout_options_init(yamd_layout_options *options) {
    if (!options) return;
    options->width = 640.0;
    options->font_size = YAMD_BOX_FONT_SIZE;
    options->line_height = 1.6;
    options->fonts = NULL;
    options->image_size = NULL;
    options->image_ctx = NULL;
    options->image_label_fallback = 0;
    options->expand_caret = 0;
    options->expand_show = 0;
    options->highlight_code = 1;
    options->code_line_numbers = 1;
    options->code_wrap = 0;
    options->preserve_softbreak = 0;
    options->preserve_spaces = 0;
    options->math_diagrams = 1;
    options->max_visual_height = 0.0;
    options->code_session = NULL;
    options->code_session_ctx = NULL;
}

/* ---------------------------------------------------------------------------
 * Flattening: inline nodes become a flat list of break-aware atoms.
 *
 * One atom is one grapheme cluster, not one code point: the cluster is the unit
 * the caret and the renderer already agree on, so a break between two atoms can
 * never split what a reader sees as one character.
 * ------------------------------------------------------------------------- */

typedef struct lay_atom {
    const char *src; /* bytes of the cluster, NULL for a synthesized space */
    size_t len;
    /* The source bytes this cluster came from. Equal to `len` unless the source
     * spelled it with an escape or an entity, in which case the model hands the
     * pair over (core/model.h). Zero for a synthesized space - a soft break has
     * a range but no text of its own. */
    size_t start;
    size_t end;
    /* A seam that puts no character on the line but does take room: a soft
     * break is a space, an inline HTML span is nothing at all. A barrier ends
     * the run before it, so no run ever spans bytes it did not turn into text -
     * which is what lets a caret count its position from the run's start. */
    int barrier;
    uint32_t cp; /* first code point; drives the break classification */
    unsigned style;
    double advance;
    /* Set for an image: the picture's height, and the source string the document
     * wrote. Text atoms leave both alone and take the line's own height. */
    int image;
    double height;
    const char *url;
    size_t url_len;
    const char *label; /* image placeholder alt text in the source */
    size_t label_len;
    /* An inline formula: the math kernel's visual box tree, already scaled to
     * the surrounding font size. The atom owns it until the line that places
     * it takes ownership (or the atom list is dropped). */
    int math;
    yamd_box *math_root;
    double math_depth;
    int hard; /* a forced break: no glyphs, ends the line */
} lay_atom;

typedef struct lay_atoms {
    lay_atom *items;
    size_t count;
    size_t cap;
    int failed;
    /* Lifetime for synthesized strings (e.g. a footnote number) whose bytes
     * runs copy in lay_block_from_atoms after lay_from_model returns. */
    char *scratch;
    size_t scratch_len;
    size_t scratch_cap;
} lay_atoms;

static const char *lay_scratch_dup(lay_atoms *out, const char *s, size_t len) {
    size_t need = out->scratch_len + len + 1;
    if (need > out->scratch_cap) {
        size_t cap = out->scratch_cap ? out->scratch_cap * 2 : 128;
        char *grown;
        while (cap < need) cap *= 2;
        grown = (char *)realloc(out->scratch, cap);
        if (!grown) {
            out->failed = 1;
            return NULL;
        }
        out->scratch = grown;
        out->scratch_cap = cap;
    }
    {
        char *dst = out->scratch + out->scratch_len;
        memcpy(dst, s, len);
        dst[len] = '\0';
        out->scratch_len += len + 1;
        return dst;
    }
}

static int lay_atoms_push(lay_atoms *list, const lay_atom *atom) {
    if (list->failed) return 0;
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 64;
        lay_atom *grown = (lay_atom *)realloc(list->items, cap * sizeof *grown);
        if (!grown) {
            list->failed = 1;
            return 0;
        }
        list->items = grown;
        list->cap = cap;
    }
    list->items[list->count++] = *atom;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Flattening: the model's atoms become break-aware layout atoms.
 *
 * The model already decided what the reader sees and which bytes each piece
 * came from (core/model.h). This pass only decides what each kind becomes:
 * text turns into atoms one character at a time, a marker is dropped (the
 * rendered state hides it) unless it reads as something, and an object becomes
 * an atom carrying the node's own geometry.
 *
 * **Consuming the model is what gives every run a source range.** An atom's
 * range is the range of the bytes behind it, so a caret offset lands in exactly
 * one run and this file never has to know how Markdown spells a bold marker, a
 * backtick fence or a `\*` escape. The walk over an atom's characters - text
 * bytes on one side, source bytes on the other - is the model's too
 * (yamd_atom_next), because it is the one that did the decoding.
 * ------------------------------------------------------------------------- */

static int lay_push_atom(lay_atoms *out, const char *src, size_t len, size_t start, size_t end,
                         uint32_t cp, unsigned style, const yamd_layout_options *options) {
    lay_atom atom;
    memset(&atom, 0, sizeof atom);
    atom.src = src;
    atom.len = len;
    atom.start = start;
    atom.end = end;
    atom.cp = cp;
    atom.style = style;
    atom.advance = yamd_font_char_advance(options->fonts, cp, style, options->font_size);
    if (style & (YAMD_FONT_SUB | YAMD_FONT_SUP)) atom.advance *= 0.75;
    return lay_atoms_push(out, &atom);
}

/* One text atom, one cluster at a time. `src` is the document's own bytes; the
 * model reads the fold lengths out of them. */
static int lay_push_text(const char *src, size_t src_len, const yamd_atom *a,
                         const yamd_layout_options *options, lay_atoms *out) {
    size_t text_at = 0;
    size_t at = a->start;
    yamd_atom_char ch;
    int rc;

    while ((rc = yamd_atom_next(src, src_len, a, &text_at, &at, &ch)) > 0) {
        uint32_t cp = 0;
        if (yamd_utf8_decode(a->text, a->text_len, ch.text_at, &cp) <= 0) cp = 0xFFFD;
        if (cp == ' ' && options->preserve_spaces && ch.src_len > 1) {
            size_t k;
            for (k = 0; k < ch.src_len; k++) {
                if (!lay_push_atom(out, a->text + ch.text_at, ch.text_len,
                                   ch.src_at + k, ch.src_at + k + 1, cp,
                                   a->style, options))
                    return 0;
            }
            continue;
        }
        if (!lay_push_atom(out, a->text + ch.text_at, ch.text_len, ch.src_at,
                           ch.src_at + ch.src_len, cp, a->style, options))
            return 0;
    }
    return rc == 0;
}

/* A seam: no text of its own, and a width the line still pays for.
 *
 * A soft break reads as a space (CommonMark §6.7), so the room is a space's. It
 * is *not* a space character in the run, because the run's text has to be the
 * decoding of the run's own bytes: the source spells the break as a newline,
 * and inside a quote as a newline plus the next line's `> `, so those bytes are
 * not one space and a run that swallowed them would put the caret of every
 * character after the break three bytes too far to the right. Splitting the run
 * gives two runs at two positions on the same line - which is what the reader
 * sees, and what a caret counts from.
 *
 * A hard break is the same seam with no width: it ends the line, and the next
 * atom starts a new one.
 */
/* Source bytes [start, end) as styled grapheme atoms: the expanded state of a
 * marker or formula, and the readable fallback when a formula cannot be laid
 * out. The bytes are the document's own, so a caret can stand inside them. */
static int lay_push_source_range(lay_atoms *out, const char *src, size_t src_len, size_t start,
                                 size_t end, unsigned style,
                                 const yamd_layout_options *options) {
    size_t k = start;
    if (!src) return 0;
    if (end > src_len) end = src_len;
    while (k < end) {
        uint32_t cp = 0;
        int nb = yamd_utf8_decode(src, src_len, k, &cp);
        size_t next;
        if (nb <= 0) {
            nb = 1;
            cp = 0xFFFD;
        }
        next = yamd_grapheme_next(src, src_len, k);
        if (next <= k) next = k + (size_t)nb;
        if (next > end) next = end;
        if (!lay_push_atom(out, src + k, next - k, k, next, cp, style, options)) return 0;
        k = next;
    }
    return 1;
}

/* An inline formula (`$...$`): parse and lay out the TeX with the math kernel,
 * scale the visual tree to the surrounding font size, and expose it as one
 * unbreakable atom whose width is the formula's. Its own baseline joins the
 * line's baseline in lay_make_line; the formula raises or deepens the line as
 * needed instead of overlapping its neighbours. A formula the kernel cannot
 * parse falls back to its source, visible and editable. */
static int lay_push_inline_math(lay_atoms *out, const yamd_atom *a, const char *src,
                                size_t src_len, const yamd_layout_options *options) {
    const yamd_md_node *node = a->node;
    const char *tex = node && node->literal ? node->literal : "";
    size_t len = node && node->literal ? node->literal_len : 0;
    yamd_math_error error;
    yamd_math_node *parsed;
    yamd_box *root;
    lay_atom atom;

    memset(&error, 0, sizeof error);
    parsed = yamd_math_parse(tex, len, &error);
    if (!parsed)
        return lay_push_source_range(out, src, src_len, a->start, a->end,
                                     a->style | YAMD_FONT_MARK, options);
    root = yamd_math_layout_fonts_style(parsed, options->fonts, YAMD_MATH_STYLE_TEXT);
    yamd_math_free(parsed);
    if (!root || !root->first_child) {
        yamd_box_free(root);
        return lay_push_source_range(out, src, src_len, a->start, a->end,
                                     a->style | YAMD_FONT_MARK, options);
    }
    lay_scale_visual(root, options->font_size / YAMD_BOX_FONT_SIZE);
    memset(&atom, 0, sizeof atom);
    atom.cp = 0xFFFC;
    atom.style = a->style;
    atom.start = a->start;
    atom.end = a->end;
    atom.advance = root->w;
    atom.height = root->h;
    atom.math = 1;
    atom.math_root = root;
    atom.math_depth = root->h - root->baseline;
    return lay_atoms_push(out, &atom);
}

static int lay_push_barrier(lay_atoms *out, const yamd_atom *a, double advance, int hard_break) {
    lay_atom atom;
    memset(&atom, 0, sizeof atom);
    atom.cp = ' ';
    atom.style = a->style;
    atom.barrier = 1;
    atom.hard = (a->node && a->node->type == YAMD_MD_LINEBREAK) || hard_break;
    atom.start = a->start;
    atom.end = a->end;
    atom.advance = advance;
    return lay_atoms_push(out, &atom);
}

static int lay_push_image(lay_atoms *out, const yamd_atom *a, const char *src, size_t src_len,
                          const yamd_layout_options *options) {
    lay_atom atom;
    const yamd_md_node *node = a->node;
    double w = 0.0, h = 0.0;
    size_t len = node && node->url ? strlen(node->url) : 0;

    /* An image that cannot be sized is dropped, not drawn as a placeholder of
     * guessed size: a wrong rectangle is worse than a missing one, because
     * every block below it moves when the real size arrives. The one exception
     * is the editor's offline fallback: a small label with the alt text, which
     * makes a line of remote badges still say what it links to. */
    if (!node || len == 0) return 1;
    if (options->image_size && options->image_size(options->image_ctx, node->url, len, &w, &h)) {
        if (w <= 0.0 || h <= 0.0) return 1;
        {
        /* Wider than the text column: scale it down, keeping its shape. This is the
         * "fit the content width" policy, and it is a layout decision - the
         * renderer gets a box it can draw, not a picture it must clip. */
        if (w > options->width) {
            h = h * options->width / w;
            w = options->width;
        }
        memset(&atom, 0, sizeof atom);
        atom.cp = 0xFFFC; /* object replacement: a character that never breaks */
        atom.style = a->style;
        atom.image = 1;
        atom.advance = w;
        atom.height = h;
        atom.url = node->url;
        atom.url_len = len;
        atom.start = a->start;
        atom.end = a->end;
        return lay_atoms_push(out, &atom);
        }
    }
    if (!options->image_label_fallback || !src) return 1;
    {
        size_t alt_start = 0, alt_len = 0;
        const char *label = NULL;
        size_t label_len = 0;
        double tw;
        if (node->first_child && node->last_child && node->first_child->start < src_len &&
            node->last_child->end > node->first_child->start) {
            alt_start = node->first_child->start;
            alt_len = (node->last_child->end < src_len ? node->last_child->end : src_len) -
                      alt_start;
        }
        if (alt_len > 0) {
            label = src + alt_start;
            label_len = alt_len;
        } else {
            /* An empty alt still says which file is missing: the path itself
             * is the placeholder label. */
            label = node->url;
            label_len = len;
        }
        tw = yamd_font_advance(options->fonts, label, label_len, a->style, options->font_size);
        memset(&atom, 0, sizeof atom);
        atom.cp = 0xFFFC;
        atom.style = a->style;
        atom.image = 1;
        atom.advance = tw + 12.0;
        atom.height = options->font_size;
        atom.url = node->url;
        atom.url_len = len;
        atom.label = label;
        atom.label_len = label_len;
        atom.start = a->start;
        atom.end = a->end;
        return lay_atoms_push(out, &atom);
    }
}

/* An inline raw HTML `<img ...>` tag: the source and alt come from attributes;
 * explicit width/height are honoured, and one missing dimension follows the
 * picture's header aspect ratio. Without a readable header the same alt/path
 * label placeholder as a Markdown image is drawn when the view asked for it. */
static int lay_push_html_image(lay_atoms *out, const yamd_atom *a, const char *src,
                               size_t src_len, const yamd_layout_options *options) {
    lay_atom atom;
    const yamd_md_node *node = a->node;
    const char *tag = node ? node->literal : NULL;
    size_t tag_len = node ? node->literal_len : 0;
    yamd_img_tag it;
    const char *url = NULL, *altp = NULL;
    size_t url_len = 0, alt_len = 0;
    double w = 0.0, h = 0.0;

    if (src && a->start < a->end && a->start < src_len) {
        tag = src + a->start;
        tag_len = (a->end < src_len ? a->end : src_len) - a->start;
    } else if ((!tag || tag_len == 0) && node && src && node->start < src_len) {
        tag = src + node->start;
        tag_len = (node->end < src_len ? node->end : src_len) - node->start;
    }
    if (!tag || !yamd_img_tag_parse(tag, tag_len, &it)) return 1;
    url = tag + it.src_start;
    url_len = it.src_len;
    if (it.alt_len) {
        altp = tag + it.alt_start;
        alt_len = it.alt_len;
    } else {
        altp = url;
        alt_len = url_len;
    }
    if (options->image_size &&
        options->image_size(options->image_ctx, url, url_len, &w, &h) &&
        w > 0.0 && h > 0.0) {
        if (it.has_width && it.has_height) {
            w = (double)it.width;
            h = (double)it.height;
        } else if (it.has_width) {
            double nw = w;
            w = (double)it.width;
            h = h * w / nw;
        } else if (it.has_height) {
            double nh = h;
            h = (double)it.height;
            w = w * h / nh;
        }
        if (w > options->width) {
            h = h * options->width / w;
            w = options->width;
        }
        memset(&atom, 0, sizeof atom);
        atom.cp = 0xFFFC;
        atom.style = a->style;
        atom.image = 1;
        atom.advance = w;
        atom.height = h;
        atom.url = url;
        atom.url_len = url_len;
        atom.start = a->start;
        atom.end = a->end;
        return lay_atoms_push(out, &atom);
    }
    if (!options->image_label_fallback) return 1;
    {
        double tw = yamd_font_advance(options->fonts, altp, alt_len, a->style, options->font_size);
        memset(&atom, 0, sizeof atom);
        atom.cp = 0xFFFC;
        atom.style = a->style;
        atom.image = 1;
        atom.advance = tw + 12.0;
        atom.height = options->font_size;
        atom.url = url;
        atom.url_len = url_len;
        atom.label = altp;
        atom.label_len = alt_len;
        atom.start = a->start;
        atom.end = a->end;
        return lay_atoms_push(out, &atom);
    }
}

/* A seam that is nothing but a line break is the structure between blocks - a
 * paragraph's own trailing "\n" - not a marker the reader typed. Showing it
 * would put a dimmed newline at the end of every careted paragraph and give
 * END a byte to stand on that the reader cannot see. */
static int lay_mark_is_break(const char *src, size_t src_len, const yamd_atom *a) {
    size_t k;
    if (!src) return 0;
    for (k = a->start; k < a->end && k < src_len; k++)
        if (src[k] != '\n' && src[k] != '\r') return 0;
    return 1;
}

/* Whitelist inline HTML tags that get a typographic style (docs/03 §3.5.2):
 * 1 = <u>, 2 = <kbd>; 0 for any other tag. */
static int lay_html_tag_kind(const char *text, size_t len, int *close_out, int *selfclose_out) {
    size_t i = 1, start;
    int kind = 0;

    if (close_out) *close_out = 0;
    if (selfclose_out) *selfclose_out = 0;
    if (!text || len < 3 || text[0] != '<') return 0;
    if (text[i] == '/') {
        if (close_out) *close_out = 1;
        i++;
    }
    start = i;
    while (i < len && ((text[i] >= 'a' && text[i] <= 'z') || (text[i] >= 'A' && text[i] <= 'Z')))
        i++;
    if (i - start == 1 && (text[start] == 'u' || text[start] == 'U')) kind = 1;
    else if (i - start == 3 && (text[start] | 0x20) == 'k' &&
             (text[start + 1] | 0x20) == 'b' && (text[start + 2] | 0x20) == 'd')
        kind = 2;
    if (!kind) return 0;
    if (i < len && text[i] != '>' && text[i] != ' ' && text[i] != '\t' &&
        text[i] != '\n' && text[i] != '\r')
        return 0;
    if (len >= 2 && text[len - 1] == '>' && text[len - 2] == '/' && selfclose_out)
        *selfclose_out = 1;
    return kind;
}

static void lay_from_model(yamd_md_document *doc, const yamd_md_node *block,
                           const yamd_layout_options *options, lay_atoms *out) {
    yamd_atoms atoms;
    const char *src;
    size_t src_len = 0;
    int i;
    int *pair_partner = NULL;
    unsigned *html_extra = NULL;

    yamd_atoms_init(&atoms);
    if (!doc || yamd_model_block(doc, block, &atoms) != 0) {
        out->failed = 1;
        return;
    }
    src = yamd_md_source(doc, &src_len);

    if (atoms.count > 0) {
        pair_partner = (int *)malloc((size_t)atoms.count * sizeof(int));
        html_extra = (unsigned *)calloc((size_t)atoms.count, sizeof(unsigned));
    }
    if ((atoms.count > 0) && (!pair_partner || !html_extra)) {
        free(pair_partner);
        free(html_extra);
        yamd_atoms_free(&atoms);
        out->failed = 1;
        return;
    }
    for (i = 0; i < atoms.count; i++) pair_partner[i] = -1;
    {
        int st_open[64], st_kind[64], sp = 0;
        for (i = 0; i < atoms.count; i++) {
            const yamd_atom *a = &atoms.items[i];
            int close = 0, selfclose = 0, kind, k;
            if (a->kind != YAMD_ATOM_TEXT || !a->node ||
                a->node->type != YAMD_MD_HTML_INLINE)
                continue;
            kind = lay_html_tag_kind(a->text, a->text_len, &close, &selfclose);
            if (!kind) continue;
            if (!close && !selfclose) {
                if (sp < 64) {
                    st_open[sp] = i;
                    st_kind[sp] = kind;
                    sp++;
                }
            } else if (close) {
                for (k = sp - 1; k >= 0; k--) if (st_kind[k] == kind) break;
                if (k >= 0) {
                    int oi = st_open[k], j;
                    pair_partner[oi] = i;
                    pair_partner[i] = oi;
                    for (j = oi + 1; j < i; j++)
                        html_extra[j] |= (kind == 1) ? YAMD_FONT_UNDERLINE : YAMD_FONT_MONO;
                    sp = k;
                }
            }
        }
    }

    for (i = 0; i < atoms.count && !out->failed; i++) {
        const yamd_atom *a = &atoms.items[i];
        switch (a->kind) {
        case YAMD_ATOM_MARK:
            if (a->text && a->text_len) {
                /* A soft break: a space's room, no space's character. */
                if (!lay_push_barrier(out, a,
                                      yamd_font_char_advance(options->fonts, ' ', a->style,
                                                             options->font_size),
                                      options->preserve_softbreak ? 1 : 0))
                    out->failed = 1;
            } else if (a->node && a->node->type == YAMD_MD_LINEBREAK) {
                if (!lay_push_barrier(out, a, 0.0, 0)) out->failed = 1;
            } else if (options->expand_show && a->node && a->end > a->start &&
                       !lay_mark_is_break(src, src_len, a) &&
                       options->expand_caret >= a->node->start &&
                       options->expand_caret <= a->node->end) {
                /* The expanded state: the marker shown as its own bytes, one atom
                 * per grapheme so it breaks and is measured like any other text,
                 * with YAMD_FONT_MARK for the muted ink and its own run (the style
                 * bit keeps it out of the run next to it). */
                if (!lay_push_source_range(out, src, src_len, a->start, a->end,
                                           a->style | YAMD_FONT_MARK, options))
                    out->failed = 1;
            }
            break;
        case YAMD_ATOM_TEXT:
            if (a->node && a->node->type == YAMD_MD_HTML_INLINE) {
                int close = 0, selfclose = 0;
                int kind = lay_html_tag_kind(a->text, a->text_len, &close, &selfclose);
                if (kind && pair_partner[i] >= 0) {
                    int partner = pair_partner[i];
                    size_t ps = atoms.items[i < partner ? i : partner].start;
                    size_t pe = atoms.items[i > partner ? i : partner].end;
                    /* <u>/<kbd> delimiters hide while rendered and show as
                     * source when the caret is anywhere in the span. */
                    if (options->expand_show && options->expand_caret >= ps &&
                        options->expand_caret <= pe) {
                        if (!lay_push_source_range(out, src, src_len, a->start, a->end,
                                                   a->style | YAMD_FONT_MARK, options))
                            out->failed = 1;
                    } else if (!lay_push_barrier(out, a, 0.0, 0)) {
                        out->failed = 1;
                    }
                } else {
                    /* Unpaired tags and HTML outside the style whitelist show
                     * their original text rather than vanishing. */
                    if (!lay_push_source_range(out, src, src_len, a->start, a->end,
                                               kind ? (a->style | YAMD_FONT_MARK) : a->style,
                                               options))
                        out->failed = 1;
                }
                break;
            }
            if (html_extra[i] != 0) {
                yamd_atom tmp = *a;
                tmp.style |= html_extra[i];
                if (!lay_push_text(src, src_len, &tmp, options, out)) out->failed = 1;
            } else if (!lay_push_text(src, src_len, a, options, out)) {
                out->failed = 1;
            }
            break;
        case YAMD_ATOM_WIDGET:
            if (a->node && a->node->type == YAMD_MD_IMAGE) {
                if (lay_push_image(out, a, src, src_len, options) < 0) out->failed = 1;
            } else if (a->node && a->node->type == YAMD_MD_FOOTNOTE_REF) {
                if (options->expand_show &&
                    options->expand_caret >= a->node->start &&
                    options->expand_caret <= a->node->end) {
                    if (!lay_push_source_range(out, src, src_len, a->start, a->end,
                                               a->style | YAMD_FONT_MARK, options))
                        out->failed = 1;
                } else {
                    char num[32];
                    int n = snprintf(num, sizeof num, "%d",
                                     a->node->level > 0 ? a->node->level : 1);
                    if (n > 0) {
                        const char *saved = lay_scratch_dup(out, num, (size_t)n);
                        if (!saved || !lay_push_atom(out, saved, (size_t)n, a->start, a->end,
                                                     (unsigned char)saved[0],
                                                     a->style | YAMD_FONT_SUP, options)) {
                            out->failed = 1;
                        } else {
                            out->items[out->count - 1].advance =
                                yamd_font_advance(options->fonts, saved, (size_t)n, a->style,
                                                  options->font_size) * 0.75;
                        }
                    }
                }
            } else if (a->node && a->node->type == YAMD_MD_MATH_INLINE) {
                if (options->expand_show &&
                    options->expand_caret >= a->node->start &&
                    options->expand_caret <= a->node->end) {
                    /* Putting the caret in an inline formula expands it to its
                     * TeX source, the same rule markers follow, so it can be
                     * edited. Leaving the range collapses it back to the formula. */
                    if (!lay_push_source_range(out, src, src_len, a->node->start, a->node->end,
                                               a->style | YAMD_FONT_MARK, options))
                        out->failed = 1;
                } else if (options->math_diagrams) {
                    if (!lay_push_inline_math(out, a, src, src_len, options)) out->failed = 1;
                } else if (!lay_push_source_range(out, src, src_len, a->node->start, a->node->end,
                                                  a->style | YAMD_FONT_MARK, options)) {
                    out->failed = 1;
                }
            } else if (a->node && (a->node->type == YAMD_MD_HTML_INLINE ||
                                   a->node->type == YAMD_MD_HTML_BLOCK)) {
                if (lay_push_html_image(out, a, src, src_len, options) < 0) out->failed = 1;
            } else if (!lay_push_barrier(out, a, 0.0, 0)) {
                out->failed = 1;
            }
            break;
        }
    }
    free(pair_partner);
    free(html_extra);
    yamd_atoms_free(&atoms);
}

/* ---------------------------------------------------------------------------
 * Break classification.
 *
 * The policy is "a break is allowed unless something forbids it": that is what
 * makes Chinese wrap between any two characters without a per-pair table, and
 * it is also what UAX #14 amounts to for Latin text once words and the marks
 * that may not be stranded are excluded. So there is deliberately no "East
 * Asian wide" range here - under this policy a Han character needs no rule of
 * its own, and a rule with no effect is worse than no rule. What does need
 * stating is the small set of pairs that must not be split.
 * ------------------------------------------------------------------------- */

static int lay_is_space(uint32_t cp) { return cp == ' ' || cp == '\t'; }

static int lay_is_word(uint32_t cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9') ||
           cp == '_' || cp == '\'' || cp == 0x2019;
}

/* Punctuation that may not start a line. */
static int lay_is_closing(uint32_t cp) {
    switch (cp) {
    case ',': case '.': case ';': case ':': case '!': case '?':
    case ')': case ']': case '}': case '%': case '/':
    case 0x3001: case 0x3002:               /* 、。 */
    case 0xFF0C: case 0xFF0E: case 0xFF1B: case 0xFF1A: case 0xFF01: case 0xFF1F:
    case 0x300D: case 0x300F: case 0x3011: case 0x3015: case 0x3009: case 0x300B:
    case 0x201D: case 0x2019: case 0x3005: case 0x301C:
        return 1;
    default:
        return 0;
    }
}

/* Punctuation that may not end a line. */
static int lay_is_opening(uint32_t cp) {
    switch (cp) {
    case '(': case '[': case '{':
    case 0xFF08: case 0x3014: case 0x300A: case 0x3008: case 0x300C: case 0x300E:
    case 0x3010: case 0x201C: case 0x2018:
        return 1;
    default:
        return 0;
    }
}

/* May a line start at atom `i` (with `i` > 0)? */
static int lay_break_before(const lay_atom *items, size_t i) {
    uint32_t prev = items[i - 1].cp;
    uint32_t cur = items[i].cp;

    if (items[i - 1].hard) return 1;
    /* A space is a break opportunity in its own right, and the space itself
     * never reaches the next line because a trailing space is trimmed. That is
     * why this rule sits above the closing-mark rule: cutting after the space
     * and letting the mark open the next line is the break UAX #14 describes,
     * while forbidding it here moves the cut to *before* the space, so the
     * following line starts with a space instead.
     *
     * Coupling to watch: a line's *leading* spaces are not trimmed today
     * (lay_trim_end only trims the tail), which is the only reason this rule
     * changes anything visible - `ab ,c` at 20 points comes out "ab" / ",c"
     * with it and "ab" / " ,c" without. Once leading spaces are trimmed both
     * policies produce the same line, this rule becomes unobservable, and it
     * should be deleted along with that fix: a rule with no effect is worse
     * than no rule. */
    if (lay_is_space(prev)) return 1;
    /* A closing mark belongs to what precedes it, an opening mark to what
     * follows: neither may be stranded at the other end of a line. */
    if (lay_is_closing(cur)) return 0;
    if (lay_is_opening(prev)) return 0;
    if (lay_is_word(prev) && lay_is_word(cur)) return 0;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Line boxes.
 * ------------------------------------------------------------------------- */

static double lay_measure(const lay_atom *items, size_t from, size_t to) {
    double width = 0.0;
    size_t i;
    for (i = from; i < to; i++) width += items[i].advance;
    return width;
}

/* Trailing spaces hang: they take up room in the source but never push a line
 * past the margin, so a break drops them. */
static size_t lay_trim_end(const lay_atom *items, size_t from, size_t to) {
    while (to > from && lay_is_space(items[to - 1].cp) && !items[to - 1].hard) to--;
    return to;
}

/* UAX#9 character classes needed by the implicit bidi resolution below. */
typedef enum lay_bidi_class {
    LAY_BIDI_NEUT = 0,
    LAY_BIDI_L,
    LAY_BIDI_R,
    LAY_BIDI_EN,
    LAY_BIDI_AN,
    LAY_BIDI_NSM
} lay_bidi_class;

static lay_bidi_class lay_bidi_classify(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return LAY_BIDI_L;
    if (cp >= 'a' && cp <= 'z') return LAY_BIDI_L;
    if (cp >= 0x41u && cp <= 0x5au) return LAY_BIDI_L;
    if (cp >= 0x61u && cp <= 0x7au) return LAY_BIDI_L;
    if (cp >= 0x00c0u && cp <= 0x02afu) return LAY_BIDI_L;
    if (cp >= 0x0370u && cp <= 0x04ffu) return LAY_BIDI_L;
    if (cp >= 0x3040u && cp <= 0x9fffu) return LAY_BIDI_L;
    if (cp >= 0xac00u && cp <= 0xd7a3u) return LAY_BIDI_L;
    if (cp >= 0x20000u && cp <= 0x2ffffu) return LAY_BIDI_L;
    if (cp == 0x200eu) return LAY_BIDI_L; /* LRM */
    if (cp >= '0' && cp <= '9') return LAY_BIDI_EN;
    if (cp >= 0x06f0u && cp <= 0x06f9u) return LAY_BIDI_EN;
    if (cp >= 0x0660u && cp <= 0x0669u) return LAY_BIDI_AN;
    if (cp == 0x200fu) return LAY_BIDI_R; /* RLM */
    if (cp >= 0x05d0u && cp <= 0x05f4u) return LAY_BIDI_R;
    if (cp >= 0xfb1du && cp <= 0xfb4fu) return LAY_BIDI_R;
    if (cp >= 0x0620u && cp <= 0x064au) return LAY_BIDI_R;
    if (cp >= 0x0671u && cp <= 0x06d3u) return LAY_BIDI_R;
    if (cp == 0x066eu || cp == 0x066fu || cp == 0x06d5u) return LAY_BIDI_R;
    if (cp == 0x06e5u || cp == 0x06e6u || cp == 0x06eeu || cp == 0x06efu) return LAY_BIDI_R;
    if (cp == 0x06ffu) return LAY_BIDI_R;
    if (cp >= 0x06fau && cp <= 0x06fcu) return LAY_BIDI_R;
    if (cp >= 0x0750u && cp <= 0x077fu) return LAY_BIDI_R;
    if (cp >= 0x08a0u && cp <= 0x08ffu) return LAY_BIDI_R;
    if (cp >= 0xfb50u && cp <= 0xfdcfu) return LAY_BIDI_R;
    if (cp >= 0xfdf0u && cp <= 0xfdffu) return LAY_BIDI_R;
    if (cp >= 0xfe70u && cp <= 0xfefcu) return LAY_BIDI_R;
    if (cp >= 0x0300u && cp <= 0x036fu) return LAY_BIDI_NSM;
    if (cp >= 0x0610u && cp <= 0x061au) return LAY_BIDI_NSM;
    if (cp >= 0x064bu && cp <= 0x065fu) return LAY_BIDI_NSM;
    if (cp == 0x0670u) return LAY_BIDI_NSM;
    if (cp >= 0x06d6u && cp <= 0x06edu) return LAY_BIDI_NSM;
    return LAY_BIDI_NEUT;
}

static int lay_bidi_strong_dir(lay_bidi_class c) {
    if (c == LAY_BIDI_R) return 1;
    if (c == LAY_BIDI_L) return 0;
    return -1;
}

/* Computes one line's visual left-to-right atom order (UAX#9 N1/N2 neutrals,
 * I1/I2 implicit levels and L2 permutation, run after line breaking as UAX#9 L1
 * specifies). Returns NULL when the line contains no strong RTL character or on
 * out-of-memory; the caller then keeps logical order. `perm[k]` receives the
 * original atom offset (relative to `from`) placed at visual position k. */
static lay_atom *lay_bidi_reorder_atoms(const lay_atom *src, size_t n, int base_level,
                                        size_t **out_perm) {
    lay_bidi_class *types = NULL;
    int *levels = NULL;
    size_t *idx = NULL, *perm = NULL;
    lay_atom *ordered = NULL;
    size_t i = 0, k = 0;
    int has_r = 0, max_level = base_level, min_odd = 0;

    *out_perm = NULL;
    if (!src || n == 0) return NULL;
    for (i = 0; i < n; i++) {
        uint32_t cp = src[i].len ? src[i].cp : (src[i].cp ? src[i].cp : (uint32_t)' ');
        lay_bidi_class c = lay_bidi_classify(cp);
        if (c == LAY_BIDI_R) has_r = 1;
    }
    if (!has_r) return NULL;

    types = (lay_bidi_class *)malloc(n * sizeof(types[0]));
    levels = (int *)malloc(n * sizeof(levels[0]));
    idx = (size_t *)malloc(n * sizeof(idx[0]));
    perm = (size_t *)malloc(n * sizeof(perm[0]));
    ordered = (lay_atom *)malloc(n * sizeof(ordered[0]));
    if (!types || !levels || !idx || !perm || !ordered) goto oom;

    for (i = 0; i < n; i++) {
        uint32_t cp = src[i].len ? src[i].cp : (src[i].cp ? src[i].cp : (uint32_t)' ');
        types[i] = lay_bidi_classify(cp);
    }
    /* N1/N2: neutral runs between two same-direction words take that direction
     * (EN/AN act as R for neighbour influence); otherwise they take the base
     * embedding direction (N2). Setting resolved types directly to L or R makes
     * the I1/I2 pass below give them the exact level. */
    i = 0;
    while (i < n) {
        size_t a, b, j;
        int prev_dir = -1, next_dir = -1;
        if (types[i] != LAY_BIDI_NEUT) {
            i++;
            continue;
        }
        a = i;
        while (i < n && types[i] == LAY_BIDI_NEUT) i++;
        b = i;
        j = a;
        while (j > 0) {
            j--;
            if (types[j] == LAY_BIDI_NSM) continue;
            if (types[j] == LAY_BIDI_L) { prev_dir = 0; break; }
            prev_dir = 1; /* R, EN or AN */
            break;
        }
        if (prev_dir < 0) prev_dir = base_level & 1;
        for (j = b; j < n; j++) {
            if (types[j] == LAY_BIDI_NSM) continue;
            if (types[j] == LAY_BIDI_L) { next_dir = 0; break; }
            next_dir = 1;
            break;
        }
        if (next_dir < 0) next_dir = base_level & 1;
        for (j = a; j < b; j++)
            types[j] = (prev_dir == next_dir)
                           ? (prev_dir == 1 ? LAY_BIDI_R : LAY_BIDI_L)
                           : (base_level & 1 ? LAY_BIDI_R : LAY_BIDI_L);
    }

    /* I1/I2 implicit levels relative to the paragraph embedding level. */
    for (i = 0; i < n; i++) {
        int lv = base_level;
        if (types[i] == LAY_BIDI_NSM) continue;
        if ((base_level & 1) == 0) {
            if (types[i] == LAY_BIDI_R) lv = base_level + 1;
            else if (types[i] == LAY_BIDI_AN) lv = base_level + 2;
        } else {
            if (types[i] != LAY_BIDI_R) lv = base_level + 1;
        }
        levels[i] = lv;
        if (lv > max_level) max_level = lv;
    }
    /* Combining marks stay attached to the character before them. */
    for (i = 0; i < n; i++) {
        if (types[i] == LAY_BIDI_NSM) levels[i] = i > 0 ? levels[i - 1] : base_level;
        if ((levels[i] & 1) && (min_odd == 0 || levels[i] < min_odd)) min_odd = levels[i];
    }
    if (min_odd == 0) min_odd = 1;

    for (i = 0; i < n; i++) idx[i] = i;
    /* L2: from the highest level down to the lowest odd level, reverse every
     * contiguous sequence whose level is at least L. */
    {
        int lv;
        for (lv = max_level; lv >= min_odd; lv--) {
            k = 0;
            while (k < n) {
                size_t end, a;
                if (levels[idx[k]] < lv) {
                    k++;
                    continue;
                }
                a = k;
                while (k < n && levels[idx[k]] >= lv) k++;
                end = k;
                if (end > a + 1) {
                    size_t lo = a, hi = end - 1;
                    while (lo < hi) {
                        size_t tmp = idx[lo];
                        idx[lo] = idx[hi];
                        idx[hi] = tmp;
                        lo++;
                        hi--;
                    }
                }
            }
        }
    }

    for (k = 0; k < n; k++) {
        ordered[k] = src[idx[k]];
        perm[k] = idx[k];
    }
    *out_perm = perm;
    free(types);
    free(levels);
    free(idx);
    return ordered;

oom:
    free(types);
    free(levels);
    free(idx);
    free(perm);
    free(ordered);
    return NULL;
}

/* One run per style, with the bytes of its atoms concatenated. */
static yamd_box *lay_make_line(const lay_atom *orig_items, size_t range_from, size_t range_to,
                               const yamd_layout_options *options, double *out_width,
                               int para_base) {
    lay_atom *ordered = NULL;
    size_t *perm = NULL;
    size_t n = range_to >= range_from ? range_to - range_from : 0;
    const lay_atom *items = orig_items + range_from;
    const size_t from = 0, to = n;
    yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
    yamd_font_metrics vertical = yamd_font_vertical(options->fonts, options->font_size);
    double content = vertical.ascent + vertical.descent;
    double text_h = options->line_height * options->font_size;
    double leading = text_h - content;
    double baseline = leading / 2.0 + vertical.ascent;
    double below = text_h - baseline;
    size_t i = from;
    size_t scan;

    if (!line) return NULL;
    if (n > 0 && para_base >= 0) {
        ordered = lay_bidi_reorder_atoms(items, n, para_base, &perm);
        if (ordered) items = ordered;
    }
    /* A picture's bottom edge sits on the baseline, so a tall picture raises the
     * baseline and carries the whole line up with it - the row keeps its 8-point
     * descent below the last character instead of clipping the text.
     *
     * Doing it the other way round (top-align the picture and let it hang below
     * the row) makes a line box that disagrees with its own children, and every
     * block underneath then overlaps the picture's bottom. */
    for (scan = from; scan < to; scan++) {
        if (items[scan].image && items[scan].height > baseline) baseline = items[scan].height;
        if (items[scan].math && items[scan].math_root) {
            const yamd_box *root = items[scan].math_root;
            double up = root->baseline;
            double down = root->h - root->baseline;
            if (up > baseline) baseline = up;
            if (down > below) below = down;
        }
    }
    for (scan = from; scan < to; scan++) {
        if (items[scan].style & YAMD_FONT_SUB) {
            yamd_font_metrics sv = yamd_font_vertical(options->fonts, options->font_size * 0.75);
            double sub_below = options->font_size * 0.15 + sv.descent;
            if (sub_below > below) below = sub_below;
        }
    }
    line->h = baseline + below;
    line->baseline = baseline;
    while (i < to) {
        unsigned style = items[i].style;
        size_t j = i;

        if (items[i].barrier) {
            /* Nothing to draw, and nothing to concatenate: the run before it and
             * the run after it are separate, at their own positions. Its width
             * was counted when the line's advance was summed. */
            i++;
            continue;
        }
        if (items[i].math) {
            yamd_box *root = items[i].math_root;
            if (!root) {
                i++;
                continue;
            }
            ((lay_atom *)items)[i].math_root = NULL;
            root->x = (line->last_child ? line->last_child->x + line->last_child->w : 0.0);
            root->y = baseline - root->baseline;
            yamd_box_append(line, root);
            i++;
            continue;
        }
        if (items[i].image) {
            yamd_box *pic = yamd_box_new(YAMD_BOX_IMAGE);
            char *url;
            if (!pic) goto fail_line;
            url = (char *)malloc(items[i].url_len + 1);
            if (!url) {
                yamd_box_free(pic);
                goto fail_line;
            }
            memcpy(url, items[i].url, items[i].url_len);
            url[items[i].url_len] = '\0';
            pic->text = url;
            pic->size = options->font_size;
            if (items[i].label && items[i].label_len) {
                pic->alt = (char *)malloc(items[i].label_len + 1);
                if (!pic->alt) {
                    yamd_box_free(pic);
                    goto fail_line;
                }
                memcpy(pic->alt, items[i].label, items[i].label_len);
                pic->alt[items[i].label_len] = '\0';
            }
            pic->w = items[i].advance;
            pic->h = items[i].height;
            pic->src_start = items[i].start;
            pic->src_end = items[i].end;
            pic->x = (line->last_child ? line->last_child->x + line->last_child->w : 0.0);
            pic->y = baseline - pic->h;
            pic->baseline = pic->h;
            yamd_box_append(line, pic);
            i++;
            continue;
        }
        size_t bytes = 0;
        size_t k;
        char *text;
        yamd_box *run;
        size_t src_start = 0, src_end = 0;
        int have_range = 0;

        /* A picture is never part of a text run, even when it carries the same
         * style: it has no bytes to concatenate, and giving it a `text` of its
         * own is what lets the renderer find the file. */
        while (j < to && items[j].style == style && !items[j].image && !items[j].math &&
               !items[j].barrier) {
            bytes += items[j].len;
            j++;
        }
        text = (char *)malloc(bytes + 1);
        if (!text) goto fail_line;
        bytes = 0;
        for (k = i; k < j; k++) {
            if (items[k].len) {
                memcpy(text + bytes, items[k].src, items[k].len);
                /* Only atoms with text set the range: a soft break has bytes in
                 * the source and none on the line, and letting it stretch the
                 * run would hand a caret a position inside the newline. Min/max
                 * keeps the range enclosing after bidi visual reordering. */
                if (!have_range || items[k].start < src_start) src_start = items[k].start;
                if (!have_range || items[k].end > src_end) src_end = items[k].end;
                have_range = 1;
            }
            bytes += items[k].len;
        }
        text[bytes] = '\0';

        run = yamd_box_new(YAMD_BOX_RUN);
        if (!run) {
            free(text);
            goto fail_line;
        }
        run->text = text;
        run->style = style;
        run->src_start = src_start;
        run->src_end = src_end;
        run->w = lay_measure(items, i, j);
        if (style & (YAMD_FONT_SUB | YAMD_FONT_SUP)) {
            double rsize = options->font_size * 0.75;
            yamd_font_metrics rv = yamd_font_vertical(options->fonts, rsize);
            run->size = rsize;
            run->baseline = rv.ascent;
            run->h = rv.ascent + rv.descent;
            run->y = (style & YAMD_FONT_SUP)
                         ? (baseline - options->font_size * 0.35 - rv.ascent)
                         : (baseline + options->font_size * 0.15 - rv.ascent);
        } else {
            run->h = content;
            run->baseline = vertical.ascent;
            /* The renderer rasterizes at the run's font size. */
            run->size = options->font_size;
            run->y = baseline - vertical.ascent;
        }
        run->x = (line->last_child ? line->last_child->x + line->last_child->w : 0.0);
        yamd_box_append(line, run);
        i = j;
    }
    line->w = lay_measure(items, from, to);
    if (out_width) *out_width = line->w;
    goto done;

fail_line:
    yamd_box_free(line);
    line = NULL;
done:
    if (ordered && perm) {
        size_t r;
        for (r = 0; r < n; r++)
            ((lay_atom *)orig_items)[range_from + perm[r]].math_root = ordered[r].math_root;
    }
    free(ordered);
    free(perm);
    return line;
}

/* Appends a line under the last one. A block's lines stack on their own, so the
 * y of every line after the first is decided here rather than left at zero: only
 * a one-line block would survive the mistake, and every other block would draw
 * its lines on top of each other. */
static void lay_append_line(yamd_box *block, yamd_box *line) {
    line->x = 0.0;
    line->y = block->last_child ? block->last_child->y + block->last_child->h : 0.0;
    yamd_box_append(block, line);
}

/* Breaks the atoms of one block into lines and stacks them into a block box. */
static yamd_box *lay_block_from_atoms(lay_atoms *list, const yamd_layout_options *options) {
    yamd_box *block = yamd_box_new(YAMD_BOX_BLOCK);
    lay_atom *items = list->items;
    size_t count = list->count;
    size_t line_start = 0;
    size_t i = 0;
    size_t opportunity = 0;
    int have_opportunity = 0;
    double cursor = 0.0;
    double widest = 0.0;
    int para_base = 0;

    if (!block) return NULL;
    for (i = 0; i < count; i++) {
        int d = lay_bidi_strong_dir(lay_bidi_classify(items[i].cp));
        if (d >= 0) {
            para_base = d;
            break;
        }
    }
    i = 0;
    while (i < count) {
        if (items[i].hard) {
            yamd_box *line = lay_make_line(items, line_start, lay_trim_end(items, line_start, i),
                                           options, NULL, para_base);
            if (!line) goto fail;
            lay_append_line(block, line);
            i++;
            line_start = i;
            cursor = 0.0;
            have_opportunity = 0;
            continue;
        }
        if (i > line_start && cursor + items[i].advance > options->width) {
            size_t cut = (have_opportunity && opportunity > line_start) ? opportunity : i;
            yamd_box *line = lay_make_line(items, line_start,
                                           lay_trim_end(items, line_start, cut), options, NULL,
                                           para_base);
            if (!line) goto fail;
            lay_append_line(block, line);
            line_start = cut;
            cursor = lay_measure(items, line_start, i);
            have_opportunity = 0;
            continue;
        }
        cursor += items[i].advance;
        i++;
        if (i < count && lay_break_before(items, i)) {
            opportunity = i;
            have_opportunity = 1;
        }
    }
    if (line_start < count || block->last_child == NULL) {
        yamd_box *line = lay_make_line(items, line_start, lay_trim_end(items, line_start, count),
                                       options, NULL, para_base);
        if (!line) goto fail;
        lay_append_line(block, line);
    }
    {
        const yamd_box *line;
        double y = 0.0;
        for (line = block->first_child; line; line = line->next) {
            if (line->w > widest) widest = line->w;
            y += line->h;
        }
        block->w = widest;
        block->h = y;
        block->baseline = block->first_child ? block->first_child->baseline : block->h;
    }
    for (i = 0; i < count; i++)
        if (items[i].math_root) yamd_box_free(items[i].math_root);
    return block;

fail:
    for (i = 0; i < count; i++)
        if (items[i].math_root) yamd_box_free(items[i].math_root);
    yamd_box_free(block);
    return NULL;
}

static yamd_box *lay_inline_block(yamd_md_document *doc, const yamd_md_node *node,
                                  const yamd_layout_options *options) {
    lay_atoms list;
    yamd_box *block;

    memset(&list, 0, sizeof list);
    (void)yamd_md_ensure_inlines(doc, (yamd_md_node *)node);
    lay_from_model(doc, node, options, &list);
    if (list.failed) {
        free(list.items);
        free(list.scratch);
        return NULL;
    }
    block = lay_block_from_atoms(&list, options);
    free(list.items);
    free(list.scratch);
    return block;
}

/* ---------------------------------------------------------------------------
 * Block metrics.
 *
 * These are this project's reference numbers, not a browser's defaults. They
 * are all exact at the 16 point base size, which is what lets a snapshot name
 * them without rounding: 0.6 x 32 = 19.2, 0.15 x 32 = 4.8, 0.75 x 16 = 12,
 * 1.5 x 16 = 24, 0.5 x 16 = 8.
 * ------------------------------------------------------------------------- */

#define LAY_RULE_THICKNESS 1.0
#define LAY_QUOTE_INDENT YAMD_QUOTE_INDENT /* where a quote's content starts */
#define LAY_QUOTE_PAD_Y YAMD_QUOTE_PAD_Y /* inner top/bottom breathing room in a quote panel */
#define LAY_MARKER_GAP 8.0          /* between a list marker and its text */
#define LAY_PARAGRAPH_SPACE 12.0    /* below a paragraph, a quote or a list */
#define LAY_RULE_SPACE 12.0         /* above and below a thematic break */
#define LAY_LOOSE_ITEM_SPACE 8.0    /* between the items of a loose list */
#define LAY_HEADING_SPACE_ABOVE 0.6 /* times the heading's own size */
#define LAY_HEADING_SPACE_BELOW 0.15
#define LAY_TABLE_CELL_PAD_X 12.0   /* left and right inside a cell */
#define LAY_TABLE_CELL_PAD_Y 8.0    /* above and below the text in a cell */

/* h1 twice the body, h2 1.5, h3 1.25, h4 to h6 the body size. */
static const double lay_heading_scale[6] = { 2.0, 1.5, 1.25, 1.0, 1.0, 1.0 };

static double lay_heading_size(int level, double base) {
    if (level < 1 || level > 6) return base;
    return base * lay_heading_scale[level - 1];
}

/* Space above and below a block, in points. Kept on the box rather than inside
 * its height so a snapshot names the spacing separately from the content. */
static void lay_space(yamd_box *box, double above, double below) {
    box->margin_top = above;
    box->margin_bottom = below;
}

typedef struct lay_context {
    const yamd_layout_options *options;
    /* The document the blocks belong to: the model needs it for the source bytes
     * behind every atom, and for a block whose inlines are still deferred. */
    yamd_md_document *doc;
    /* Inside a list item the item owns the spacing, so the blocks it contains
     * add none: a paragraph keeping its 12 points inside a tight list is
     * exactly what "tight" says not to do. */
    int in_list;
} lay_context;

static yamd_box *lay_run(const char *s, size_t len, unsigned style, double x, double width,
                         double y, size_t src_start, size_t src_end,
                         const yamd_layout_options *options);

/* The end of the source line holding `pos` (before its line break), and where
 * the next line starts. Both are clamped to `len`; `next` may be NULL. */
static size_t lay_line_end_at(const char *s, size_t len, size_t pos, size_t *next) {
    size_t e = pos;
    while (e < len && s[e] != '\n' && s[e] != '\r') e++;
    if (next) {
        if (e < len) {
            if (s[e] == '\r' && e + 1 < len && s[e + 1] == '\n') *next = e + 2;
            else *next = e + 1;
        } else {
            *next = e;
        }
    }
    return e;
}

/* One empty body line at source offset `offset`: the box an empty list item or
 * a blank line inside a quote stands for. The zero-width run records where the
 * caret belongs (src_start == src_end, like a blank line in a code block) and
 * carries the line metrics so the caret is drawn at the content column instead
 * of at the block's left edge. */
static yamd_box *lay_placeholder_line(size_t offset, const lay_context *ctx) {
    double size = ctx->options->font_size;
    yamd_font_metrics vertical = yamd_font_vertical(ctx->options->fonts, size);
    double line_h = ctx->options->line_height * size;
    double leading = line_h - (vertical.ascent + vertical.descent);
    yamd_box *block = yamd_box_new(YAMD_BOX_BLOCK);
    yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
    yamd_box *run;

    if (!block) return NULL;
    if (!line) {
        yamd_box_free(block);
        return NULL;
    }
    if (leading < 0.0) leading = 0.0;
    run = lay_run("", 0, YAMD_FONT_REGULAR, 0.0, 0.0, leading / 2.0, offset, offset,
                  ctx->options);
    if (!run) {
        yamd_box_free(line);
        yamd_box_free(block);
        return NULL;
    }
    line->h = line_h;
    line->baseline = leading / 2.0 + vertical.ascent;
    yamd_box_append(line, run);
    yamd_box_append(block, line);
    block->h = line_h;
    block->baseline = line->baseline;
    block->role = YAMD_BOX_ROLE_PARAGRAPH;
    return block;
}

/* Lays out the inline content of `node` at `width` and `font_size`, so a
 * heading is the same code path at a larger size. */
static yamd_box *lay_text_block(const yamd_md_node *node, double width, double font_size,
                                const lay_context *ctx) {
    yamd_layout_options scaled = *ctx->options;
    scaled.width = width;
    scaled.font_size = font_size;
    return lay_inline_block(ctx->doc, node, &scaled);
}

/* A run with its own copy of `len` bytes, placed inside a line. The caller
 * passes the line's own vertical geometry, so every run in a line shares one
 * baseline. */
static yamd_box *lay_run(const char *s, size_t len, unsigned style, double x, double width,
                         double y, size_t src_start, size_t src_end,
                         const yamd_layout_options *options) {
    yamd_font_metrics vertical = yamd_font_vertical(options->fonts, options->font_size);
    yamd_box *run = yamd_box_new(YAMD_BOX_RUN);
    char *copy;

    if (!run) return NULL;
    run->src_start = src_start;
    run->src_end = src_end;
    copy = (char *)malloc(len + 1);
    if (!copy) {
        yamd_box_free(run);
        return NULL;
    }
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    run->text = copy;
    run->style = style;
    run->x = x;
    run->y = y;
    run->w = width;
    run->h = vertical.ascent + vertical.descent;
    run->baseline = vertical.ascent;
    run->size = options->font_size;
    return run;
}

/* Stacks the block children of `parent` into a box of `type`, each child laid
 * out at `width`. The container's height is its content: the last child's
 * bottom edge, with no trailing margin, so a document ends where its text ends.
 * Returns NULL only when an allocation failed. */
static yamd_box *lay_blocks(const yamd_md_node *parent, yamd_box_type type, double width,
                            const lay_context *ctx);

/* The marker a list item shows. A canonical bullet replaces whatever character
 * the source used: the marker is a property of the list, not of the text. */
static void lay_item_marker(const yamd_md_node *list, int index, char *out, size_t cap) {
    if (list->ordered) {
        snprintf(out, cap, "%d%c", list->list_start + index, list->list_delim ? list->list_delim : '.');
    } else {
        /* U+2022 BULLET. Written as an escape so the byte sequence does not
         * depend on the source encoding; four bytes, terminator included. */
        memcpy(out, "\xE2\x80\xA2", 4);
    }
}

/* Splits the next source line out of a code literal: [*cursor, *end) is the
 * line, and *cursor moves past the terminator. Returns 0 when no line is left,
 * so an empty literal is one empty line and a trailing newline closes the last
 * line instead of opening another - which is what an editor shows.
 *
 * Both the counting pass and the layout pass below use this, on purpose: two
 * copies of the splitting rule would disagree about a CR-LF pair or a trailing
 * newline, and the gutter would then be sized for a line count nobody lays out.
 */
static int lay_code_span(const char *s, size_t len, size_t *cursor, size_t *end) {
    size_t i = *cursor;
    if (i > len) return 0;
    *end = i;
    while (*end < len && s[*end] != '\n' && s[*end] != '\r') (*end)++;
    if (*end >= len) {
        *cursor = len + 1; /* the last line has no terminator */
        return 1;
    }
    *cursor = (s[*end] == '\r' && *end + 1 < len && s[*end + 1] == '\n') ? *end + 2 : *end + 1;
    if (*cursor >= len) *cursor = len + 1; /* a trailing terminator opens no line */
    return 1;
}

/* One visual row of a code line: the optional number right-aligned in the
 * gutter, then the segment [seg_start, seg_end) of `text` in the code column,
 * both monospace. Syntax spans cover the whole logical line; a wrapped row
 * takes the part of each span that falls inside its segment, so every run
 * still tiles the row's bytes and carries its lexical kind. Without spans the
 * segment is one plain run. The gutter number is not in the source at all
 * (src_start == src_end == 0), which is what lets a caret in the code column
 * map to exactly one run. */
static yamd_box *lay_code_row(const char *text, size_t seg_start, size_t seg_end,
                              int show_number, int number, double gutter, double code_x,
                              size_t src_start, const yamd_syntax_span *spans, int span_count,
                              const yamd_layout_options *options) {
    double size = options->font_size;
    yamd_font_metrics vertical = yamd_font_vertical(options->fonts, size);
    double leading = options->line_height * size - (vertical.ascent + vertical.descent);
    double seg_w = yamd_font_advance(options->fonts, text + seg_start, seg_end - seg_start,
                                     YAMD_FONT_MONO, size);
    yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
    int runs = 0;

    if (!line) return NULL;
    line->h = options->line_height * size;
    line->baseline = leading / 2.0 + vertical.ascent;
    line->w = code_x + seg_w;
    if (show_number) {
        char digits[16];
        double label_w;
        yamd_box *label;
        snprintf(digits, sizeof digits, "%d", number);
        label_w = yamd_font_advance(options->fonts, digits, strlen(digits), YAMD_FONT_MONO, size);
        label = lay_run(digits, strlen(digits), YAMD_FONT_MONO,
                        YAMD_CODE_PAD_X + gutter - label_w, label_w, leading / 2.0, 0, 0, options);
        if (!label) {
            yamd_box_free(line);
            return NULL;
        }
        yamd_box_append(line, label);
    }
    if (span_count > 0) {
        double x = code_x;
        int k;
        for (k = 0; k < span_count; k++) {
            const yamd_syntax_span *sp = &spans[k];
            size_t from = sp->start > seg_start ? sp->start : seg_start;
            size_t to = sp->start + sp->len < seg_end ? sp->start + sp->len : seg_end;
            double w;
            yamd_box *run;
            if (from >= to) continue;
            w = yamd_font_advance(options->fonts, text + from, to - from, YAMD_FONT_MONO, size);
            run = lay_run(text + from, to - from, YAMD_FONT_MONO, x, w, leading / 2.0,
                          src_start + from, src_start + to, options);
            if (!run) {
                yamd_box_free(line);
                return NULL;
            }
            run->syntax = sp->kind;
            yamd_box_append(line, run);
            runs++;
            x += w;
        }
    }
    if (runs == 0) {
        yamd_box *run = lay_run(text + seg_start, seg_end - seg_start, YAMD_FONT_MONO, code_x,
                                seg_w, leading / 2.0, src_start + seg_start,
                                src_start + seg_end, options);
        if (!run) {
            yamd_box_free(line);
            return NULL;
        }
        yamd_box_append(line, run);
    }
    return line;
}

/* Splits [0, len) into wrapped visual segments for `wrap_width` points of
 * monospace text. Returns the end offset of the segment starting at `from`:
 * always at least one grapheme cluster, and never splitting a cluster. */
static size_t lay_code_wrap_end(const char *text, size_t len, size_t from, double wrap_width,
                                const yamd_layout_options *options) {
    size_t pos = from;
    double acc = 0.0;
    while (pos < len) {
        size_t next = yamd_grapheme_next(text, len, pos);
        double w;
        if (next <= pos) next = pos + 1;
        w = yamd_font_advance(options->fonts, text + pos, next - pos, YAMD_FONT_MONO,
                              options->font_size);
        if (acc + w > wrap_width + 0.0001 && pos > from) break;
        acc += w;
        pos = next;
    }
    return pos;
}

/* A fenced code block: numbers, monospace text, one line box per source line
 * (or per wrapped visual row when code_wrap is on).
 *
 * Without wrapping it ignores the available width by design. Wrapping code
 * changes what the code says, so the block keeps its natural width and the
 * viewport grows a horizontal scrollbar when that width is more than the
 * column offers; a test cannot see a scrollbar, so it asserts the property
 * that makes one appear. With code_wrap the text is split at the column edge
 * into as many rows as it needs; only the first row of a source line carries
 * its number, and the rows share the source line's syntax spans. */
static yamd_box *lay_code_block(const yamd_md_node *node, const lay_context *ctx) {
    const char *s = node->literal ? node->literal : "";
    size_t len = node->literal ? node->literal_len : 0;
    double size = ctx->options->font_size;
    double digit_w = yamd_font_char_advance(ctx->options->fonts, '0', YAMD_FONT_MONO, size);
    double line_h = ctx->options->line_height * size;
    double gutter, code_x, widest = 0.0, y = YAMD_CODE_HEADER_HEIGHT + YAMD_CODE_PAD_Y, wrap_width;
    size_t cursor = 0, end = 0, lines = 0, digits = 2, k = 0;
    size_t content;
    yamd_box *block, *line;
    int number = 0, line_index = 0, show_numbers = ctx->options->code_line_numbers ? 1 : 0;
    const yamd_syntax_definition *lang = NULL;
    const yamd_syntax_session *session = NULL;
    int use_session = 0;
    yamd_syntax_state syn_state;

    yamd_syntax_state_init(&syn_state);
    if (ctx->options->highlight_code && node->info && node->info_len) {
        lang = yamd_syntax_lookup(node->info, node->info_len);
        if (lang && yamd_syntax_is_plain(lang)) lang = NULL;
    }
    if (lang && ctx->options->code_session) {
        const yamd_syntax_session *cached = NULL;
        if (ctx->options->code_session(ctx->options->code_session_ctx, node, &cached)) {
            if (cached && yamd_syntax_session_matches(cached, lang, s, len)) {
                session = cached;
                use_session = 1;
            } else {
                /* Pending (or a stale cache the view is about to drop): draw
                 * the plain text now; the coloured pass follows once the
                 * background session is ready. */
                lang = NULL;
            }
        }
    }

    while (lay_code_span(s, len, &cursor, &end)) lines++;
    if (show_numbers) {
        for (k = lines; k >= 100; k /= 10) digits++;
        gutter = digit_w * (double)digits;
        code_x = YAMD_CODE_PAD_X + gutter + YAMD_CODE_GAP;
    } else {
        gutter = 0.0;
        code_x = YAMD_CODE_PAD_X;
    }
    wrap_width = ctx->options->code_wrap ? ctx->options->width - code_x - YAMD_CODE_PAD_X : 0.0;
    if (!(wrap_width > 0.0)) wrap_width = 0.0;

    block = yamd_box_new(YAMD_BOX_BLOCK);
    if (!block) return NULL;
    block->role = YAMD_BOX_ROLE_CODE;
    if (node->info && node->info_len) {
        size_t a = 0, b = node->info_len;
        while (a < b && (node->info[a] == ' ' || node->info[a] == '\t')) a++;
        while (b > a && (node->info[b - 1] == ' ' || node->info[b - 1] == '\t')) b--;
        if (b > a) {
            block->alt = (char *)malloc(b - a + 1);
            if (!block->alt) {
                yamd_box_free(block);
                return NULL;
            }
            memcpy(block->alt, node->info + a, b - a);
            block->alt[b - a] = '\0';
        }
    }
    /* The literal starts after the opening fence; the block's own range starts
     * at the fence. A caret in the fence lands on the block, a caret in the code
     * lands on the line - which is why the two numbers are not the same one. */
    content = node->content_start;
    if (content < node->start || content > node->end) content = node->start;
    cursor = 0;
    for (;;) {
        size_t start = cursor; /* lay_code_span moves the cursor past the line */
        size_t line_len, seg;
        const yamd_syntax_span *spans = NULL;
        int span_count = 0, owned = 0;
        yamd_syntax_tokens tokens;
        if (!lay_code_span(s, len, &cursor, &end)) break;
        line_len = end - start;
        ++number;
        if (use_session) {
            spans = yamd_syntax_session_spans(session, line_index, &span_count);
        } else if (lang && !yamd_syntax_is_plain(lang)) {
            yamd_syntax_tokens_init(&tokens);
            if (yamd_syntax_scan_line(lang, s + start, line_len, &syn_state, &tokens) != 0) {
                yamd_syntax_tokens_free(&tokens);
                goto fail;
            }
            spans = tokens.items;
            span_count = tokens.count;
            owned = 1;
        }
        seg = 0;
        do {
            size_t seg_end;
            if (wrap_width > 0.0 && seg < line_len)
                seg_end = lay_code_wrap_end(s + start, line_len, seg, wrap_width, ctx->options);
            else
                seg_end = line_len;
            if (seg_end <= seg) seg_end = line_len;
            line = lay_code_row(s + start, seg, seg_end, show_numbers && seg == 0, number, gutter,
                                code_x, content + start, spans, span_count, ctx->options);
            if (!line) {
                if (owned) yamd_syntax_tokens_free(&tokens);
                goto fail;
            }
            line->x = 0.0;
            line->y = y;
            y += line_h;
            if (line->w > widest) widest = line->w;
            yamd_box_append(block, line);
            seg = seg_end;
        } while (seg < line_len);
        if (owned) yamd_syntax_tokens_free(&tokens);
        line_index++;
    }
    block->w = widest + YAMD_CODE_PAD_X;
    block->h = y + YAMD_CODE_PAD_Y;
    block->baseline = block->first_child ? block->first_child->y + block->first_child->baseline : y;
    lay_space(block, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return block;

fail:
    yamd_box_free(block);
    return NULL;
}

/* The alignment of the `index`-th cell of a row: 0 none, 1 left, 2 center,
 * 3 right (core/md.h). Every row's cells carry the same alignments, so reading
 * them per cell means the layout never has to remember which row was the
 * header. */
static int lay_cell_align(const yamd_md_node *row, int index) {
    const yamd_md_node *cell = row ? row->first_child : NULL;
    while (cell && index > 0) {
        cell = cell->next;
        index--;
    }
    return cell ? cell->align : 0;
}

/* A table: rows of cells, where a column's width comes from the delimiter row's
 * dash count (FR-TBL-005) and the table spans the available width.
 *
 * Taking the widths from the source rather than from the content is not a
 * shortcut: it is what keeps the table still. With content-measured columns,
 * typing one character into a cell would widen a column and shift every other
 * one, on every keystroke. The dash ratio is fixed by the file, so a cell edit
 * reflows only that cell's lines. The price is that a cell whose content cannot
 * fit its column overflows it instead of widening it - which is the same
 * treatment a long word gets in a narrow paragraph, and the same escape the
 * user has in Typora: drag the column, and the dashes change.
 */
/* Typography that belongs to a whole block (a table's header row is bold)
 * reaches every text run below its content box. Bold is synthetic stroke ink
 * in the renderer and a bold font flag in PDF export; it does not change
 * advances, so the cell measurements stay as laid out. */
static void lay_add_style(yamd_box *box, unsigned style) {
    yamd_box *child;
    if (!box) return;
    if (box->type == YAMD_BOX_RUN) box->style |= style;
    for (child = box->first_child; child; child = child->next) lay_add_style(child, style);
}

static yamd_box *lay_table(const yamd_md_node *node, double width, const lay_context *ctx) {
    double size = ctx->options->font_size;
    yamd_box *box = yamd_box_new(YAMD_BOX_BLOCK);
    const yamd_md_node *row;
    yamd_box **cells = NULL;
    double *col_w = NULL;
    double y = 0.0;
    int columns = node->columns > 0 ? node->columns : 0;
    int body_index = 0;
    int total = 0;
    int i;

    if (!box) return NULL;
    box->role = YAMD_BOX_ROLE_TABLE;
    if (columns <= 0) {
        /* No delimiter row, no columns: an empty table still needs a box so the
         * blocks after it are not laid out on top of it. */
        box->w = 0.0;
        box->h = 0.0;
        box->baseline = 0.0;
        lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        return box;
    }
    col_w = (double *)malloc((size_t)columns * sizeof *col_w);
    cells = (yamd_box **)calloc((size_t)columns, sizeof *cells);
    if (!col_w || !cells) goto fail;
    /* A missing or zero dash count still means "this column exists", so it
     * weighs 1: a table never collapses a column to nothing. */
    for (i = 0; i < columns; i++) {
        int d = node->col_dashes ? node->col_dashes[i] : 1;
        total += d > 0 ? d : 1;
    }
    for (i = 0; i < columns; i++) {
        int d = node->col_dashes ? node->col_dashes[i] : 1;
        col_w[i] = width * (double)(d > 0 ? d : 1) / (double)total;
    }

    for (row = node->first_child; row; row = row->next) {
        const yamd_md_node *cell;
        yamd_box *row_box;
        /* No "at least one line" floor here: a cell's content always lays at
         * least one line - an empty cell included, which is why the row is one
         * line tall on its own. A floor would be a branch nothing can reach,
         * since every table row is created with one cell per column.
         *
         * Every child of a table is a row - md_make_table_row is the only thing
         * that appends to one - so the loop below skips no child: a "skip this
         * one" branch would guard a tree the parser cannot build. */
        double row_h = 0.0;
        double x = 0.0;
        int laid = 0;

        /* First pass: lay the cells to learn the tallest one, because every
         * cell in the row is that tall. The `laid < columns` bound is an array
         * bound, not a policy: the parser gives every row exactly `columns`
         * cells, and a stray extra cell must not run off `cells[]`. */
        for (cell = row->first_child; cell && laid < columns; cell = cell->next, laid++) {
            double content_w = col_w[laid] - 2.0 * LAY_TABLE_CELL_PAD_X;
            cells[laid] = lay_text_block(cell, content_w > 0.0 ? content_w : 0.0, size, ctx);
            if (!cells[laid]) goto fail;
            if (row == node->first_child) lay_add_style(cells[laid], YAMD_FONT_BOLD);
            if (cells[laid]->h > row_h) row_h = cells[laid]->h;
        }
        row_box = yamd_box_new(YAMD_BOX_BLOCK);
        if (!row_box) goto fail;
        /* GFM puts the header row first and the delimiter row right after it, so
         * the first child is the header - not "the row before the one with
         * dashes", which the tree no longer has a node for. */
        row_box->role = row == node->first_child ? YAMD_BOX_ROLE_TABLE_HEAD : YAMD_BOX_ROLE_TABLE_ROW;
        /* Alternating body rows carry a zebra flag in `shape` (unused on row
         * boxes): pure paint metadata, ignored by layout snapshots. */
        if (row == node->first_child) {
            row_box->shape = 0;
        } else {
            row_box->shape = (body_index % 2 == 1) ? 1 : 0;
            body_index++;
        }
        for (i = 0; i < laid; i++) {
            double content_w = col_w[i] - 2.0 * LAY_TABLE_CELL_PAD_X;
            int align = lay_cell_align(row, i);
            yamd_box *cell_box = yamd_box_new(YAMD_BOX_BLOCK);
            if (!cell_box) {
                yamd_box_free(row_box);
                goto fail;
            }
            cell_box->role = YAMD_BOX_ROLE_TABLE_CELL;
            /* Alignment moves the content inside the column, never the column:
             * a right-aligned short cell ends where a long one ends, and they
             * start at different x. It is applied per line, not to the content
             * block as a whole: a wrapped cell right-aligned as a block would
             * leave its short lines ragged on the left and its longest line
             * touching the pad, which is neither "right" nor readable. */
            if (align == 3 || align == 2) {
                yamd_box *line;
                for (line = cells[i]->first_child; line; line = line->next) {
                    double slack = content_w - line->w;
                    if (slack <= 0.0) continue;
                    line->x = align == 3 ? slack : slack / 2.0;
                }
            }
            cell_box->x = x;
            cell_box->y = 0.0;
            cell_box->w = col_w[i];
            cell_box->h = row_h + 2.0 * LAY_TABLE_CELL_PAD_Y;
            cells[i]->x = LAY_TABLE_CELL_PAD_X;
            cells[i]->y = LAY_TABLE_CELL_PAD_Y;
            yamd_box_append(cell_box, cells[i]);
            cells[i] = NULL;
            yamd_box_append(row_box, cell_box);
            x += col_w[i];
        }
        row_box->w = width;
        row_box->h = row_h + 2.0 * LAY_TABLE_CELL_PAD_Y;
        row_box->baseline = row_box->h;
        row_box->x = 0.0;
        row_box->y = y;
        y += row_box->h;
        yamd_box_append(box, row_box);
    }
    free(col_w);
    free(cells);
    box->w = width;
    box->h = y;
    box->baseline = box->first_child ? box->first_child->baseline : y;
    lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return box;

fail:
    if (cells) {
        for (i = 0; i < columns; i++) yamd_box_free(cells[i]);
    }
    free(col_w);
    free(cells);
    yamd_box_free(box);
    return NULL;
}

/* One item: the marker hanging on the left, the content column next to it.
 * The content is laid out at the reduced width, so every line of it - not just
 * the first - starts at the same x. That is the hanging indent. */
static yamd_box *lay_item(const yamd_md_node *item, int index, const yamd_md_node *list,
                          double width, const lay_context *ctx) {
    lay_context inner = *ctx;
    double size = ctx->options->font_size;
    double leading =
        ctx->options->line_height * size -
        (yamd_font_vertical(ctx->options->fonts, size).ascent +
         yamd_font_vertical(ctx->options->fonts, size).descent);
    char marker[16];
    size_t len;
    double marker_w, content_x;
    yamd_box *box = yamd_box_new(YAMD_BOX_BLOCK);
    yamd_box *label, *content;

    if (!box) return NULL;
    box->role = YAMD_BOX_ROLE_ITEM;
    if (item->task) {
        /* A task item's checkbox replaces the bullet/number in the hanging
         * marker. Its source range is the `[ ]`/`[x]` bytes found between the
         * item marker and its content; a click on the box toggles exactly
         * those bytes. */
        const char *src = NULL;
        size_t src_len = 0, i, box_start = item->start, box_end = item->start;
        src = yamd_md_source(ctx->doc, &src_len);
        if (src) {
            for (i = item->start; i + 2 < src_len; i++) {
                if (src[i] == '[' &&
                    (src[i + 1] == ' ' || src[i + 1] == 'x' || src[i + 1] == 'X') &&
                    src[i + 2] == ']') {
                    box_start = i;
                    box_end = i + 3;
                    break;
                }
                if (src[i] == '\n' || src[i] == '\r') break;
            }
        }
        marker_w = size;
        len = 0;
        label = yamd_box_new(YAMD_BOX_CHECKBOX);
        if (!label) {
            yamd_box_free(box);
            return NULL;
        }
        label->checked = item->task == 2;
        label->size = size;
        label->src_start = box_start;
        label->src_end = box_end;
        label->w = size;
        label->h = size;
    } else {
        lay_item_marker(list, index, marker, sizeof marker);
        len = strlen(marker);
        marker_w = yamd_font_advance(ctx->options->fonts, marker, len, YAMD_FONT_REGULAR, size);
        label = NULL;
    }
    /* The content column is the marker plus the gap, so a marker wider than the
     * indent pushes the text right instead of overlapping it: a bullet or a
     * one-digit number is 16 points wide and lands on 24, while "10." is 24 and
     * lands on 32. There is deliberately no "at least the indent" clamp - it
     * could never fire, because every marker is at least two characters wide,
     * and an unreachable branch is as bad as an unused rule. */
    content_x = marker_w + LAY_MARKER_GAP;

    inner.in_list = 1;
    content = lay_blocks(item, YAMD_BOX_BLOCK, width - content_x, &inner);
    if (!content) {
        yamd_box_free(box);
        return NULL;
    }
    if (!content->first_child) {
        /* An empty item (`- `, `1.`) has no paragraph child, but its line is
         * still a line: without one line of height the item collapses, the
         * next item draws over its marker, and the caret below the list looks
         * like it jumped to the following line. The placeholder run sits after
         * the marker, where typing will put the item's text. */
        const char *msrc;
        size_t msrc_len = 0, off = item->end;
        yamd_box *line;
        msrc = yamd_md_source(ctx->doc, &msrc_len);
        if (msrc && item->start < msrc_len) {
            /* The caret lives at the end of the source line, before its line
             * break (which is also where item->end stops when there is one). */
            off = lay_line_end_at(msrc, msrc_len, item->start, NULL);
        }
        line = lay_placeholder_line(off, &inner);
        if (!line) {
            yamd_box_free(content);
            yamd_box_free(box);
            return NULL;
        }
        yamd_box_append(content, line);
        content->h = line->h;
        content->baseline = line->baseline;
    }
    /* Same vertical geometry as a run inside a line, so the marker's baseline
     * sits on the first line's baseline. A canonical bullet replaces whatever
     * character the source used, so it has no source range: it is the list's,
     * not the text's. */
    if (!label) {
        label = lay_run(marker, len, YAMD_FONT_REGULAR, 0.0, marker_w, leading / 2.0, 0, 0,
                        ctx->options);
        if (!label) {
            yamd_box_free(content);
            yamd_box_free(box);
            return NULL;
        }
    } else if (content->first_child) {
        const yamd_box *line = content->first_child;
        label->y = line->y + (line->h - label->h) / 2.0;
        if (label->y < 0.0) label->y = 0.0;
    }
    content->x = content_x;
    content->y = 0.0;
    yamd_box_append(box, label);
    yamd_box_append(box, content);
    box->w = content_x + content->w;
    box->h = content->h;
    box->baseline = content->baseline;
    return box;
}

/* A list is a stack of items. A tight list puts them edge to edge; a loose one -
 * any blank line between two items - separates them. */
static yamd_box *lay_list(const yamd_md_node *node, double width, const lay_context *ctx) {
    yamd_box *box = yamd_box_new(YAMD_BOX_BLOCK);
    const yamd_md_node *item;
    double cursor = 0.0;
    double widest = 0.0;
    int index = 0;

    if (!box) return NULL;
    box->role = YAMD_BOX_ROLE_LIST;
    for (item = node->first_child; item; item = item->next) {
        yamd_box *laid;
        if (item->type != YAMD_MD_ITEM) continue;
        laid = lay_item(item, index, node, width, ctx);
        if (!laid) {
            yamd_box_free(box);
            return NULL;
        }
        laid->x = 0.0;
        laid->y = box->last_child ? cursor + (node->tight ? 0.0 : LAY_LOOSE_ITEM_SPACE) : 0.0;
        cursor = laid->y + laid->h;
        if (laid->w > widest) widest = laid->w;
        yamd_box_append(box, laid);
        index++;
    }
    box->w = widest;
    box->h = cursor;
    lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return box;
}

/* Scales a whole visual box tree (math or diagram) uniformly: positions are
 * relative to the parent, so every coordinate and the text size scale with it. */
static void lay_scale_visual(yamd_box *box, double scale) {
    yamd_box *child;
    int i;
    if (!box || scale == 1.0) return;
    box->x *= scale;
    box->y *= scale;
    box->w *= scale;
    box->h *= scale;
    box->baseline *= scale;
    if (box->size > 0.0) box->size *= scale;
    if (box->route && box->route_count > 0) {
        for (i = 0; i < box->route_count * 2; i++) box->route[i] *= scale;
    }
    if (box->has_label_pos) {
        box->label_x *= scale;
        box->label_y *= scale;
    }
    for (child = box->first_child; child; child = child->next) lay_scale_visual(child, scale);
}

/* Wraps a visual box tree in a centered block: the available width is the
 * block's width, the tree is scaled by the body size and, when still wider
 * than the column, shrunk to fit. An unparseable formula or diagram falls
 * back to its source as a code block so the reader still sees something and
 * the following blocks are never laid out on top of it. */
static yamd_box *lay_visual_block(yamd_box *root, const yamd_md_node *node, double width,
                                  const lay_context *ctx) {
    yamd_box *block;
    double base = ctx->options->font_size;
    double scale = base / YAMD_BOX_FONT_SIZE;
    if (!root->first_child) {
        yamd_box_free(root);
        return lay_code_block(node, ctx);
    }
    if (root->w > width && root->w > 0.0 && width > 0.0) {
        double fit = width / root->w;
        if (fit < scale) scale = fit;
    }
    if (ctx->options->max_visual_height > 0.0 && root->h > ctx->options->max_visual_height) {
        double fit = ctx->options->max_visual_height / root->h;
        if (fit < scale) scale = fit;
    }
    lay_scale_visual(root, scale);
    block = yamd_box_new(YAMD_BOX_BLOCK);
    if (!block) {
        yamd_box_free(root);
        return NULL;
    }
    block->role = YAMD_BOX_ROLE_NONE;
    block->w = width;
    block->h = root->h;
    block->baseline = root->baseline;
    root->x = width > root->w ? (width - root->w) / 2.0 : 0.0;
    root->y = 0.0;
    yamd_box_append(block, root);
    lay_space(block, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return block;
}

/* One error line carrying the cause and source position in the theme's error
 * ink. Its run has no source range and non-empty text, so neither hit testing
 * nor caret placement ever stops on it (FR-WYS-023 / FR-MATH-006). */
static yamd_box *lay_visual_error_line(const char *kind, const char *lit, size_t lit_len,
                                       size_t pos, const char *message, const lay_context *ctx) {
    char buf[512];
    size_t i, line = 1, col = 1, mlen;
    yamd_layout_options opts = *ctx->options;
    yamd_box *line_box = yamd_box_new(YAMD_BOX_LINE);
    yamd_box *run;
    yamd_font_metrics vertical;
    double size = ctx->options->font_size * 0.875;
    double line_h, leading, adv;

    if (size < 10.0) size = 10.0;
    if (pos > lit_len) pos = lit_len;
    for (i = 0; lit && i < pos; i++) {
        if (lit[i] == '\n') {
            line++;
            col = 1;
        } else {
            col++;
        }
    }
    snprintf(buf, sizeof buf, "%s error at line %u, column %u (offset %u): %s", kind,
             (unsigned)line, (unsigned)col, (unsigned)pos, message ? message : "invalid syntax");
    if (!line_box) return NULL;
    opts.font_size = size;
    vertical = yamd_font_vertical(opts.fonts, size);
    line_h = opts.line_height * size;
    leading = line_h - (vertical.ascent + vertical.descent);
    if (leading < 0.0) leading = 0.0;
    mlen = strlen(buf);
    adv = yamd_font_advance(opts.fonts, buf, mlen, YAMD_FONT_REGULAR, size);
    run = lay_run(buf, mlen, YAMD_FONT_REGULAR, YAMD_CODE_PAD_X, adv, leading / 2.0, 0, 0, &opts);
    if (!run) {
        yamd_box_free(line_box);
        return NULL;
    }
    run->role = YAMD_BOX_ROLE_ERROR;
    line_box->role = YAMD_BOX_ROLE_ERROR;
    line_box->w = run->x + adv;
    line_box->h = line_h;
    line_box->baseline = leading / 2.0 + vertical.ascent;
    yamd_box_append(line_box, run);
    return line_box;
}

/* Collapsed invalid formula/diagram: keep the source as a code card (role stays
 * CODE) and pin the diagnostic row to the bottom of the card. */
static yamd_box *lay_visual_fallback_code(const yamd_md_node *node, const lay_context *ctx,
                                          const char *kind, size_t pos, const char *message) {
    yamd_box *code = lay_code_block(node, ctx);
    yamd_box *err;
    double base_y;
    if (!code) return NULL;
    if (!kind) return code;
    err = lay_visual_error_line(kind, node->literal ? node->literal : "",
                                node->literal ? node->literal_len : 0, pos, message, ctx);
    if (!err) return code;
    base_y = code->last_child ? code->last_child->y + code->last_child->h
                              : YAMD_CODE_HEADER_HEIGHT + YAMD_CODE_PAD_Y;
    err->x = 0.0;
    err->y = base_y + 2.0;
    yamd_box_append(code, err);
    code->h = err->y + err->h + YAMD_CODE_PAD_Y;
    if (err->w + YAMD_CODE_PAD_X > code->w) code->w = err->w + YAMD_CODE_PAD_X;
    return code;
}

/* Shared "source plus preview" editor part for block formulas and diagrams
 * (TC-MATH-012): the editable source card on top, the live preview below when
 * the source parses, otherwise the error row underneath the source. Caller
 * gives ownership of `preview` (a laid-out visual wrapper block, or NULL). */
static yamd_box *lay_visual_edit_container(const yamd_md_node *node, double width,
                                           const lay_context *ctx, yamd_box *preview,
                                           const char *kind, size_t pos, const char *message) {
    yamd_box *source = lay_code_block(node, ctx);
    yamd_box *container;
    double cursor, widest;
    if (!source) {
        yamd_box_free(preview);
        return NULL;
    }
    container = yamd_box_new(YAMD_BOX_BLOCK);
    if (!container) {
        yamd_box_free(source);
        yamd_box_free(preview);
        return NULL;
    }
    container->role = YAMD_BOX_ROLE_NONE;
    source->x = 0.0;
    source->y = 0.0;
    source->margin_top = 0.0;
    source->margin_bottom = 0.0;
    yamd_box_append(container, source);
    cursor = source->h;
    widest = source->w > width ? source->w : width;
    if (preview) {
        preview->x = 0.0;
        preview->y = cursor + YAMD_CODE_GAP;
        preview->margin_top = 0.0;
        preview->margin_bottom = 0.0;
        yamd_box_append(container, preview);
        cursor = preview->y + preview->h;
        if (preview->w > widest) widest = preview->w;
    } else if (kind) {
        yamd_box *err = lay_visual_error_line(kind, node->literal ? node->literal : "",
                                              node->literal ? node->literal_len : 0, pos, message, ctx);
        if (err) {
            err->x = 0.0;
            err->y = cursor + 4.0;
            yamd_box_append(container, err);
            cursor = err->y + err->h;
            if (err->w > widest) widest = err->w;
        }
    }
    container->w = widest;
    container->h = cursor;
    container->baseline = source->baseline;
    lay_space(container, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return container;
}

static int lay_visual_is_editing(const yamd_md_node *node, const lay_context *ctx) {
    return ctx->options->expand_show && ctx->options->expand_caret >= node->start &&
           ctx->options->expand_caret <= node->end;
}

static yamd_box *lay_math_block(const yamd_md_node *node, double width, const lay_context *ctx) {
    const char *src = node->literal ? node->literal : "";
    size_t len = node->literal ? node->literal_len : 0;
    int editing = lay_visual_is_editing(node, ctx);
    yamd_math_error error;
    yamd_math_node *parsed;
    yamd_box *root;
    memset(&error, 0, sizeof error);
    parsed = yamd_math_parse(src, len, &error);
    if (!parsed) {
        if (!editing)
            return lay_visual_fallback_code(node, ctx, "Formula", error.position, error.message);
        return lay_visual_edit_container(node, width, ctx, NULL, "Formula", error.position,
                                         error.message);
    }
    root = yamd_math_layout_fonts_style(parsed, ctx->options->fonts,
                                        YAMD_MATH_STYLE_DISPLAY);
    yamd_math_free(parsed);
    if (!root || !root->first_child) {
        yamd_box_free(root);
        if (!editing) return lay_code_block(node, ctx);
        return lay_visual_edit_container(node, width, ctx, NULL, NULL, 0, NULL);
    }
    if (!editing) return lay_visual_block(root, node, width, ctx);
    {
        yamd_box *preview = lay_visual_block(root, node, width, ctx);
        return lay_visual_edit_container(node, width, ctx, preview, preview ? NULL : "Formula",
                                         0, "preview unavailable");
    }
}

static int lay_diagram_hint(const yamd_md_node *node) {
    const char *s = node->info;
    size_t a = 0, b = node->info ? node->info_len : 0;
    if (!s) return 0;
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    if (b - a == 8 && memcmp(s + a, "sequence", 8) == 0) return 2;
    if (b - a == 4 && memcmp(s + a, "flow", 4) == 0) return 1;
    return 0;
}

static yamd_box *lay_diagram_block(const yamd_md_node *node, double width,
                                   const lay_context *ctx) {
    const char *src = node->literal ? node->literal : "";
    size_t len = node->literal ? node->literal_len : 0;
    int editing = lay_visual_is_editing(node, ctx);
    yamd_diag *diag = yamd_diag_parse(src, len, lay_diagram_hint(node));
    yamd_box *root;
    if (!diag) {
        if (!editing)
            return lay_visual_fallback_code(node, ctx, "Diagram", 0, "could not parse diagram");
        return lay_visual_edit_container(node, width, ctx, NULL, "Diagram", 0,
                                         "could not parse diagram");
    }
    root = yamd_diag_layout(diag);
    yamd_diag_free(diag);
    if (!root || !root->first_child) {
        yamd_box_free(root);
        if (!editing)
            return lay_visual_fallback_code(node, ctx, "Diagram", 0,
                                            "diagram has no nodes or participants");
        return lay_visual_edit_container(node, width, ctx, NULL, "Diagram", 0,
                                         "diagram has no nodes or participants");
    }
    if (!editing) return lay_visual_block(root, node, width, ctx);
    {
        yamd_box *preview = lay_visual_block(root, node, width, ctx);
        return lay_visual_edit_container(node, width, ctx, preview, preview ? NULL : "Diagram",
                                         0, "preview unavailable");
    }
}

/* Shows a block's source bytes line by line (HTML blocks outside the image and
 * center-div cases, and an expanded [TOC] block). */
static yamd_box *lay_plain_source_block(const yamd_md_node *node, double width, double base,
                                        const lay_context *ctx) {
    const char *src = NULL;
    size_t src_len = 0, pos = node->start, limit, next = 0;
    double line_h = ctx->options->line_height * base;
    yamd_font_metrics vertical = yamd_font_vertical(ctx->options->fonts, base);
    double leading = line_h - (vertical.ascent + vertical.descent);
    yamd_box *block = yamd_box_new(YAMD_BOX_BLOCK);
    yamd_layout_options opts = *ctx->options;

    src = yamd_md_source(ctx->doc, &src_len);
    limit = node->end < src_len ? node->end : src_len;
    if (limit < pos) limit = pos;
    if (leading < 0.0) leading = 0.0;
    if (!block) return NULL;
    opts.width = width;
    opts.font_size = base;
    block->w = width;
    block->role = YAMD_BOX_ROLE_PARAGRAPH;
    for (;;) {
        size_t le = lay_line_end_at(src, src_len, pos, &next);
        yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
        yamd_box *run;
        size_t len;
        double adv;

        if (le > limit) le = limit;
        if (le < pos) le = pos;
        if (!line) {
            yamd_box_free(block);
            return NULL;
        }
        len = le - pos;
        adv = yamd_font_advance(opts.fonts, len && src ? src + pos : "", len,
                                YAMD_FONT_REGULAR, base);
        run = lay_run(len && src ? src + pos : "", len, YAMD_FONT_REGULAR, 0.0, adv,
                      leading / 2.0, pos, le, &opts);
        if (!run) {
            yamd_box_free(line);
            yamd_box_free(block);
            return NULL;
        }
        line->w = adv;
        line->h = line_h;
        line->baseline = leading / 2.0 + vertical.ascent;
        line->y = block->last_child ? block->last_child->y + block->last_child->h : 0.0;
        yamd_box_append(line, run);
        yamd_box_append(block, line);
        block->h = line->y + line->h;
        if (next <= pos) break;
        pos = next;
        if (pos >= limit) break; /* a trailing break opens no extra line */
    }
    block->baseline = block->first_child ? block->first_child->baseline : base;
    return block;
}

static void lay_toc_collect(const yamd_md_node *n, const yamd_md_node **out, int *count, int cap,
                            int *min_level) {
    const yamd_md_node *c;
    if (!n) return;
    if (n->type == YAMD_MD_HEADING) {
        if (*count < cap) out[(*count)++] = n;
        if (n->level >= 1 && n->level <= 6 && n->level < *min_level) *min_level = n->level;
    }
    for (c = n->first_child; c; c = c->next)
        lay_toc_collect(c, out, count, cap, min_level);
}

static char *lay_toc_heading_text(yamd_md_document *md, const yamd_md_node *h, size_t *len_out,
                                  size_t *sa, size_t *sb) {
    yamd_atoms atoms;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    int i, got = 0;

    yamd_atoms_init(&atoms);
    (void)yamd_md_ensure_inlines(md, (yamd_md_node *)h);
    if (yamd_model_block(md, h, &atoms) == 0) {
        for (i = 0; i < atoms.count; i++) {
            const yamd_atom *a = &atoms.items[i];
            if (a->kind != YAMD_ATOM_TEXT || !a->text || a->text_len == 0) continue;
            if (a->node && a->node->type == YAMD_MD_HTML_INLINE) continue;
            if (len + a->text_len + 1 > cap) {
                size_t nc = cap ? cap * 2 : 64;
                char *nb;
                while (nc < len + a->text_len + 1) nc *= 2;
                nb = (char *)realloc(buf, nc);
                if (!nb) break;
                buf = nb;
                cap = nc;
            }
            if (!buf) break;
            if (!got) {
                *sa = a->start;
                got = 1;
            }
            *sb = a->end;
            memcpy(buf + len, a->text, a->text_len);
            len += a->text_len;
        }
    }
    yamd_atoms_free(&atoms);
    if (!got) {
        *sa = h->start;
        *sb = h->end;
    }
    while (len > 0 && (buf[len - 1] == ' ' || buf[len - 1] == '\t' || buf[len - 1] == '\r'))
        len--;
    if (!buf) buf = (char *)malloc(1);
    if (buf) buf[len] = '\0';
    *len_out = len;
    return buf;
}

/* Renders `[TOC]` as the document's heading list without touching its source
 * bytes: the view synthesizes boxes, while the document keeps `[TOC]`. A caret
 * inside the block expands it back to its `[TOC]` source. Clicking an entry's
 * run places the caret in that heading's source range. */
static yamd_box *lay_toc_block(const yamd_md_node *node, double width, const lay_context *ctx) {
    const char *src;
    size_t src_len = 0, toc_end;
    double base = ctx->options->font_size;
    double line_h = ctx->options->line_height * base;
    yamd_font_metrics vertical = yamd_font_vertical(ctx->options->fonts, base);
    double leading = line_h - (vertical.ascent + vertical.descent);

    src = yamd_md_source(ctx->doc, &src_len);
    toc_end = lay_line_end_at(src, src_len, node->start, NULL);
    if (ctx->options->expand_show && ctx->options->expand_caret >= node->start &&
        ctx->options->expand_caret <= toc_end)
        return lay_plain_source_block(node, width, base, ctx);

    {
        const yamd_md_node *heads[1024];
        int count = 0, min_level = 7, k;
        yamd_box *block = yamd_box_new(YAMD_BOX_BLOCK);
        yamd_layout_options opts = *ctx->options;
        double cursor = 0.0;

        if (leading < 0.0) leading = 0.0;
        if (!block) return NULL;
        opts.font_size = base;
        opts.width = width;
        lay_toc_collect(yamd_md_root_const(ctx->doc), heads, &count, 1024, &min_level);
        block->w = width;
        block->role = YAMD_BOX_ROLE_PARAGRAPH;

        if (count == 0) {
            yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
            yamd_box *run = lay_run("", 0, YAMD_FONT_REGULAR, 0.0, 0.0, leading / 2.0,
                                    node->start, node->start, &opts);
            if (!line || !run) {
                yamd_box_free(line);
                yamd_box_free(run);
                yamd_box_free(block);
                return NULL;
            }
            line->h = line_h;
            line->baseline = leading / 2.0 + vertical.ascent;
            yamd_box_append(line, run);
            yamd_box_append(block, line);
            block->h = line_h;
        } else {
            for (k = 0; k < count; k++) {
                const yamd_md_node *h = heads[k];
                double indent = h->level > min_level ? (h->level - min_level) * 18.0 : 0.0;
                size_t tlen = 0, sa = 0, sb = 0;
                char *title = lay_toc_heading_text(ctx->doc, h, &tlen, &sa, &sb);
                yamd_box *line;
                yamd_box *run;
                double adv;

                if (!title) {
                    yamd_box_free(block);
                    return NULL;
                }
                adv = yamd_font_advance(opts.fonts, title, tlen, YAMD_FONT_LINK, base);
                line = yamd_box_new(YAMD_BOX_LINE);
                run = lay_run(title, tlen, YAMD_FONT_LINK, indent, adv, leading / 2.0, sa, sb,
                              &opts);
                free(title);
                if (!line || !run) {
                    yamd_box_free(line);
                    yamd_box_free(run);
                    yamd_box_free(block);
                    return NULL;
                }
                line->w = indent + adv;
                line->h = line_h;
                line->baseline = leading / 2.0 + vertical.ascent;
                line->y = cursor;
                yamd_box_append(line, run);
                yamd_box_append(block, line);
                cursor += line_h;
            }
            block->h = cursor;
        }
        block->baseline = block->first_child ? block->first_child->baseline : base;
        lay_space(block, 0.0, LAY_PARAGRAPH_SPACE);
        return block;
    }
}

/* Lays out one child node. Returns 0 with a box, 1 when the type is not laid
 * out yet, and -1 when an allocation failed; NULL alone would not say which. */
static int lay_one_block(const yamd_md_node *node, double width, const lay_context *ctx,
                         yamd_box **out) {
    double base = ctx->options->font_size;
    yamd_box *box = NULL;

    *out = NULL;
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        box = lay_text_block(node, width, base, ctx);
        if (box) {
            box->role = YAMD_BOX_ROLE_PARAGRAPH;
            lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        }
        break;
    case YAMD_MD_HEADING: {
        double size = lay_heading_size(node->level, base);
        box = lay_text_block(node, width, size, ctx);
        /* The space scales with the heading, not with the body: an h1 that
         * pushed the same 19.2 points as an h4 would look bolted on. */
        if (box) {
            box->role = YAMD_BOX_ROLE_HEADING;
            lay_space(box, ctx->in_list ? 0.0 : size * LAY_HEADING_SPACE_ABOVE,
                      ctx->in_list ? 0.0 : size * LAY_HEADING_SPACE_BELOW);
        }
        break;
    }
    case YAMD_MD_THEMATIC_BREAK:
        box = yamd_box_rule(width, LAY_RULE_THICKNESS);
        if (box) {
            box->role = YAMD_BOX_ROLE_RULE;
            lay_space(box, LAY_RULE_SPACE, LAY_RULE_SPACE);
        }
        break;
    case YAMD_MD_BLOCK_QUOTE: {
        yamd_box *child;
        box = lay_blocks(node, YAMD_BOX_BLOCK, width - LAY_QUOTE_INDENT, ctx);
        if (box) {
            int alert_header = node->admonition >= 1 && node->admonition <= 5 ? 1 : 0;
            box->role = YAMD_BOX_ROLE_QUOTE;
            box->admonition = alert_header ? node->admonition : 0;
            for (child = box->first_child; child; child = child->next) {
                child->x = LAY_QUOTE_INDENT;
            }
            /* Blank quote lines after the last child have no paragraph node of
             * their own, yet they are still part of the quote: the bar has to
             * reach them and the caret has to sit inside them. An empty quote
             * (`> `) gets one placeholder line per source line; after content,
             * a `>` separator is folded into the paragraph gap and only the
             * empty paragraph slot waiting for input keeps a line. */
            {
                const char *src;
                size_t src_len = 0, from, to, pos, next;
                size_t offs[32];
                int n = 0;
                src = yamd_md_source(ctx->doc, &src_len);
                from = node->last_child ? node->last_child->end : node->start;
                if (from < node->start) from = node->start;
                to = node->end <= src_len ? node->end : src_len;
                if (src && from < to) {
                    pos = from;
                    while (pos < to && n < (int)(sizeof offs / sizeof offs[0])) {
                        size_t i, le = lay_line_end_at(src, src_len, pos, &next);
                        if (le > to) le = to;
                        for (i = pos; i < le; i++) {
                            if (src[i] != ' ' && src[i] != '\t' && src[i] != '>') break;
                        }
                        if (i < le) break; /* not a blank quote line */
                        offs[n++] = le;
                        if (next <= pos) break;
                        pos = next;
                    }
                }
                if (n > 0) {
                    int visible = box->first_child ? (n >= 2 ? n - 1 : 1) : n;
                    int k, first = n - visible;
                    double cursor = box->h;
                    if (box->last_child) cursor += box->last_child->margin_bottom;
                    for (k = first; k < n; k++) {
                        yamd_box *ph = lay_placeholder_line(offs[k], ctx);
                        if (!ph) {
                            yamd_box_free(box);
                            return -1;
                        }
                        ph->x = LAY_QUOTE_INDENT;
                        ph->y = cursor;
                        cursor += ph->h;
                        yamd_box_append(box, ph);
                    }
                    box->h = cursor;
                    if (box->first_child) box->baseline = box->first_child->baseline;
                }
            }
            /* The indent is part of the quote's width, so the box still hugs its
             * content the way a paragraph does. Vertical inner padding keeps the
             * first and last baselines off the callout panel's rounded edge. A
             * GitHub Alert reserves its header strip (icon + title) above the
             * body; plain quotes keep the original single-text-row height. */
            {
                double top = LAY_QUOTE_PAD_Y +
                             (box->admonition ? YAMD_ALERT_HEADER_HEIGHT : 0.0);
                for (child = box->first_child; child; child = child->next)
                    child->y += top;
                box->h += top + LAY_QUOTE_PAD_Y;
                if (box->first_child) box->baseline += top;
            }
            box->w += LAY_QUOTE_INDENT;
            lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        }
        break;
    }
    case YAMD_MD_CODE_BLOCK:
        box = lay_code_block(node, ctx);
        break;
    case YAMD_MD_HTML_BLOCK: {
        /* A raw HTML block whose whole content is one <img ...> tag draws the
         * picture like an inline image atom would; other HTML blocks are not
         * laid out here (the centre-div wrapper is handled by lay_blocks). */
        size_t ts = 0, te = 0;
        const char *lit = node->literal;
        size_t lit_len = node->literal_len;
        if (!lit || !lit_len) {
            size_t doc_len = 0;
            lit = yamd_md_source(ctx->doc, &doc_len);
            if (lit && node->start < doc_len) {
                lit += node->start;
                lit_len = doc_len - node->start;
            }
        }
        if (!lit || !yamd_img_tag_block_range(lit, 0, lit_len, &ts, &te)) {
            /* Center-div wrapper tags stay zero-height containers; any other
             * HTML block displays its source (FR-MD-021) so it is visible and
             * reachable instead of leaving a boxless hole in the column. */
            if (yamd_layout_html_center_tag(node) != 0) return 1;
            box = lay_plain_source_block(node, width, base, ctx);
            if (box) lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
            break;
        }
        box = lay_text_block(node, width, base, ctx);
        if (box) {
            box->role = YAMD_BOX_ROLE_PARAGRAPH;
            lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        }
        break;
    }
    case YAMD_MD_FOOTNOTE_DEF:
        box = lay_text_block(node, width, base, ctx);
        if (box) {
            box->role = YAMD_BOX_ROLE_PARAGRAPH;
            lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        }
        break;
    case YAMD_MD_TOC:
        box = lay_toc_block(node, width, ctx);
        break;
    case YAMD_MD_LIST:
        box = lay_list(node, width, ctx);
        break;
    case YAMD_MD_TABLE:
        box = lay_table(node, width, ctx);
        break;
    case YAMD_MD_MATH_BLOCK:
        if (!ctx->options->math_diagrams) return 1;
        box = lay_math_block(node, width, ctx);
        break;
    case YAMD_MD_DIAGRAM_BLOCK:
        if (!ctx->options->math_diagrams) return 1;
        box = lay_diagram_block(node, width, ctx);
        break;
    default:
        return 1; /* not laid out yet; see the note in core/layout.h */
    }
    if (!box) return -1;
    *out = box;
    return 0;
}

/* Raw HTML used as a layout wrapper: `<div align="center">` opens a centered
 * span and `</div>` closes it. The tags themselves are markup, not text, so
 * they are not laid out (same as every other HTML block today); the blocks
 * between them get centered. Returns +1 for an opening center div, -1 for a
 * closing div, 0 for any other block. */
int yamd_layout_html_center_tag(const yamd_md_node *node) {
    const char *s;
    size_t len, i, j;
    int close = 0, center = 0;

    if (!node || node->type != YAMD_MD_HTML_BLOCK || !node->literal) return 0;
    s = node->literal;
    len = node->literal_len;
    i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    if (i + 1 >= len || s[i] != '<') return 0;
    i++;
    if (i < len && s[i] == '/') {
        close = 1;
        i++;
    }
    if (len - i < 3) return 0;
    if ((s[i] | 0x20) != 'd' || (s[i + 1] | 0x20) != 'i' || (s[i + 2] | 0x20) != 'v') return 0;
    i += 3;
    if (i < len && s[i] != '>' && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n')
        return 0;
    while (i < len && s[i] != '>') {
        if ((s[i] | 0x20) == 'a' && i + 5 < len && (s[i + 1] | 0x20) == 'l' &&
            (s[i + 2] | 0x20) == 'i' && (s[i + 3] | 0x20) == 'g' && (s[i + 4] | 0x20) == 'n') {
            j = i + 5;
            while (j < len && (s[j] == ' ' || s[j] == '\t' || s[j] == '\r' || s[j] == '\n'))
                j++;
            if (j < len && s[j] == '=') {
                j++;
                while (j < len &&
                       (s[j] == ' ' || s[j] == '\t' || s[j] == '\r' || s[j] == '\n'))
                    j++;
                if (j < len && (s[j] == '"' || s[j] == '\'')) {
                    char q = s[j++];
                    size_t end = j;
                    while (end < len && s[end] != q) end++;
                    if (end - j == 6) {
                        size_t k;
                        center = 1;
                        for (k = 0; k < 6; k++)
                            if ((s[j + k] | 0x20) != "center"[k]) center = 0;
                    }
                    j = end < len ? end + 1 : end;
                }
            }
            i = j;
            continue;
        }
        i++;
    }
    if (close) return -1;
    return center ? 1 : 0;
}

/* Centres a block inside `width`: a text block's lines are each centred on
 * their own width (a wrapped paragraph reads as centred lines); any other
 * block moves whole. */
void yamd_layout_center_box(yamd_box *block, double width) {
    if (!block) return;
    if (block->first_child && block->first_child->type == YAMD_BOX_LINE) {
        yamd_box *line;
        for (line = block->first_child; line; line = line->next)
            line->x = line->w < width ? (width - line->w) / 2.0 : 0.0;
        block->w = width;
    } else if (block->w < width) {
        block->x = (width - block->w) / 2.0;
    }
}

static yamd_box *lay_blocks(const yamd_md_node *parent, yamd_box_type type, double width,
                            const lay_context *ctx) {
    yamd_box *box = yamd_box_new(type);
    const yamd_md_node *child;
    double cursor = 0.0;
    double widest = 0.0;
    int center = 0;

    if (!box) return NULL;
    for (child = parent->first_child; child; child = child->next) {
        yamd_box *block = NULL;
        int rc, tag;
        tag = yamd_layout_html_center_tag(child);
        if (tag > 0) {
            center++;
            continue;
        }
        if (tag < 0 && center > 0) {
            center--;
            continue;
        }
        rc = lay_one_block(child, width, ctx, &block);
        if (rc < 0) {
            yamd_box_free(box);
            return NULL;
        }
        if (rc > 0) continue;
        block->x = 0.0;
        if (center > 0) yamd_layout_center_box(block, width);
        /* The first block ignores its margin_top: the container owns the space
         * above it, so a quote's first paragraph does not start 12 points down
         * and a document does not open with a blank band. */
        block->y = box->last_child
                       ? cursor + box->last_child->margin_bottom + block->margin_top
                       : 0.0;
        cursor = block->y + block->h;
        if (block->x + block->w > widest) widest = block->x + block->w;
        yamd_box_append(box, block);
    }
    box->w = widest;
    box->h = cursor;
    box->baseline = box->first_child ? box->first_child->baseline : cursor;
    return box;
}

yamd_box *yamd_layout_document(const yamd_md_document *doc, const yamd_layout_options *options) {
    yamd_layout_options defaults;
    lay_context ctx;
    const yamd_md_node *root;

    if (!doc) return NULL;
    if (!options) {
        yamd_layout_options_init(&defaults);
        options = &defaults;
    }
    yamd_md_settle((yamd_md_document *)doc);
    root = yamd_md_root_const(doc);
    if (!root) return NULL;
    ctx.options = options;
    /* The model may have to parse a block's inlines (defer_inlines), which
     * writes into the tree. That is a cache fill, not an edit - the document's
     * text is untouched - so the cast is the honest place to say so. */
    ctx.doc = (yamd_md_document *)(void *)doc;
    ctx.in_list = 0;
    return lay_blocks(root, YAMD_BOX_COLUMN, options->width, &ctx);
}

int yamd_layout_block(yamd_md_document *doc, const yamd_md_node *node,
                      const yamd_layout_options *options, yamd_box **out) {
    yamd_layout_options defaults;
    lay_context ctx;

    if (!doc || !node || !out) return -1;
    *out = NULL;
    if (!options) {
        yamd_layout_options_init(&defaults);
        options = &defaults;
    }
    ctx.options = options;
    ctx.doc = doc;
    ctx.in_list = 0;
    return lay_one_block(node, options->width, &ctx, out);
}

char *yamd_layout_line_text(const yamd_box *line) {
    const yamd_box *run;
    size_t total = 0;
    size_t used = 0;
    char *text;

    if (!line) return NULL;
    for (run = line->first_child; run; run = run->next) {
        if (run->text) total += strlen(run->text);
    }
    text = (char *)malloc(total + 1);
    if (!text) return NULL;
    for (run = line->first_child; run; run = run->next) {
        size_t len;
        if (!run->text) continue;
        len = strlen(run->text);
        memcpy(text + used, run->text, len);
        used += len;
    }
    text[used] = '\0';
    return text;
}
