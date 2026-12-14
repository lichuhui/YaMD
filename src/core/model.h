/* The display model: the layer between the syntax tree and the layout
 * (docs/04 §4.4.4, docs/06 §6.5.5).
 *
 * The model answers one question: "what does the reader see at this position,
 * and which source bytes is it?" It answers it with a flat sequence of atoms
 * per block:
 *
 *   TEXT    a run of same-styled text the reader sees, one source range
 *   MARK    a source marker: hidden in the rendered state (`**`, `## `, a list
 *           bullet), dimmed in the expanded state
 *   WIDGET  something drawn as an object: a picture, a formula, a checkbox, a
 *           rule. No caret can stop inside it; it can be selected as a whole.
 *
 * The sequence covers the block's source range exactly: no gap, no overlap
 * (invariant I3). That is what makes the mapping between "screen position" and
 * "source offset" total - every byte of a block belongs to exactly one atom, so
 * a caret offset always lands somewhere and a hit test always names a byte.
 *
 * **Seams are markers.** A container's range minus its children's ranges is,
 * by definition, the markers that belong to the container: `**bold**` is a
 * STRONG [0,8) holding TEXT [2,6), so [0,2) and [6,8) are the stars. This is
 * why the model never needs to know what a delimiter looks like - it reads the
 * geometry the parser already recorded. The exceptions are the few places where
 * a leaf's range is wider than its content (a code span's backticks) or where a
 * marker hides an object (a task item's checkbox); both are named below.
 *
 * The model does not lay out, does not draw and does not know the theme. An
 * atom carries style bits and a pointer to the node it came from, and nothing
 * else; width is the layout's business (the two meet in the text view, M4).
 */
#ifndef YAMD_CORE_MODEL_H
#define YAMD_CORE_MODEL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct yamd_md_document;
struct yamd_md_node;

typedef enum yamd_atom_kind {
    YAMD_ATOM_TEXT = 0,
    YAMD_ATOM_MARK,
    YAMD_ATOM_WIDGET
} yamd_atom_kind;

typedef struct yamd_atom {
    yamd_atom_kind kind;
    size_t start;        /* first byte of the source range, inclusive */
    size_t end;          /* one past the last byte */
    /* What the rendered state shows. TEXT: the decoded literal (`\*` shows one
     * character, `&amp;` shows `&`), which is why the text can be shorter than
     * the range. MARK: NULL when hidden, or the character it reads as (a soft
     * break shows a space). WIDGET: NULL - the object's look is the renderer's.
     * The bytes are borrowed from the document's arena; they live as long as
     * the document, and a NUL is not promised, so `text_len` is the length. */
    const char *text;
    size_t text_len;
    unsigned style;      /* YAMD_FONT_* bits, inherited down the inline tree */
    /* The node this atom came from: the inline node for TEXT and WIDGET, the
     * container for a MARK seam. The expansion set is a set of node ids, so
     * "is this marker shown" is a lookup on this pointer (docs/03 §3.5). */
    const struct yamd_md_node *node;
} yamd_atom;

typedef struct yamd_atoms {
    yamd_atom *items;
    int count;
    int cap;
} yamd_atoms;

void yamd_atoms_init(yamd_atoms *atoms);
void yamd_atoms_free(yamd_atoms *atoms);

/* One character of an atom's text and the source bytes that produced it. */
typedef struct yamd_atom_char {
    size_t text_at;  /* byte offset of the character in atom->text */
    size_t text_len;
    size_t src_at;   /* byte offset, in the document, of the bytes it came from */
    size_t src_len;
} yamd_atom_char;

/* Walks the characters of `atom`'s text in order, each with its source range.
 *
 * The model owns this correspondence because it owns the decoding: `\*` is two
 * source bytes and one character, `&amp;` is five and one, and everything else
 * is one text byte per source byte. Nothing above this layer has to know either
 * rule - a layout uses this walk to put a source range on every run, and a caret
 * uses it to turn an offset into a position.
 *
 * `*text_at` and `*src_at` are the walk's position: start them at 0 and at
 * `atom->start`. `src` is the document's own bytes. Returns 1 while a character
 * is produced, 0 at the end of the atom, -1 when the atom asks for bytes past
 * the source (a bug in the model, which the cover check reports first). */
int yamd_atom_next(const char *src, size_t src_len, const yamd_atom *atom, size_t *text_at,
                   size_t *src_at, yamd_atom_char *out);

/* Builds the flat atom sequence of `block` into `out`, which must be
 * initialized (and is not emptied first: the caller frees it). `block` may be
 * any block, container or leaf; its children's inlines must already be parsed
 * (yamd_md_ensure_inlines), which the reading path does anyway.
 *
 * Returns 0, or -1 when an allocation fails (out keeps whatever it had). */
int yamd_model_block(const struct yamd_md_document *doc, const struct yamd_md_node *block,
                     yamd_atoms *out);

/* Where a cover broke, without saying which block it was - the arithmetic half
 * of the check, so a test can hand it a broken sequence and see it say so. */
typedef struct yamd_atom_gap {
    size_t at;   /* the first byte with no atom, or the byte two atoms claim */
    int overlap; /* 1: an atom starts before `at` is covered
                  * 0: no atom covers `at` */
} yamd_atom_gap;

/* Does `atoms` cover [start, end) exactly - every byte once, in order? Returns
 * 0 when it does, 1 when it does not (and fills *out when out is not NULL), -1
 * when the sequence is unusable (out of order). */
int yamd_atoms_cover(const yamd_atoms *atoms, size_t start, size_t end, yamd_atom_gap *out);

/* Where the cover of a block broke. */
typedef struct yamd_model_violation {
    const struct yamd_md_node *block; /* the block whose atoms do not cover it */
    yamd_atom_gap gap;
} yamd_model_violation;

/* Checks invariant I3 over every top-level block of the document: the atoms of
 * a block cover its range exactly. Returns 0 when the invariant holds, 1 when
 * it does not (and fills *out when out is not NULL), -1 when an allocation
 * fails.
 *
 * The document is not const because a block's inlines may still be deferred
 * (yamd_md_options.defer_inlines): the check has to ask for them, exactly as
 * the layout does. */
int yamd_model_check(struct yamd_md_document *doc, yamd_model_violation *out);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_MODEL_H */
