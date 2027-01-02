/* Block layout: Markdown nodes in, device-independent boxes out
 * (docs/04 §4.4.5, docs/06 §6.5.4).
 *
 * This is the read-only path M3 delivers: a document is laid out into a column
 * of blocks, each block into lines, each line into styled runs. Nothing here
 * touches a window, a GPU or a font file, so the whole thing is testable in a
 * plain process and its snapshots are reproducible.
 *
 * Scope so far: paragraphs, headings, block quotes, lists, thematic breaks, code
 * blocks and tables. Images, math and diagrams are skipped (no box, no height)
 * until their own case lands - a half-laid-out table would be worse than a
 * missing one, because the height index and scroll anchoring would believe it.
 *
 * The block metrics are reference numbers of this project, not a browser's
 * defaults; core/layout.c states them and TC-LAY-005 pins them. A block's space
 * above and below lives on the box (`margin_top`, `margin_bottom`) instead of
 * inside its height, so a snapshot can name the spacing separately from the
 * content: two blocks are `margin_bottom + margin_top` apart, and the first
 * block inside a container ignores its margin_top because the container owns
 * the outside space.
 */
#ifndef YAMD_CORE_LAYOUT_H
#define YAMD_CORE_LAYOUT_H

#include <stddef.h>

#include "core/display.h"

#ifdef __cplusplus
extern "C" {
#endif

struct yamd_md_document;
struct yamd_md_node;
struct yamd_syntax_session;

struct yamd_font_chain;

typedef /* Code block card chrome (core/layout.c, core/render.c and the shell's code
 * controls all share these numbers). A fenced block is drawn as a rounded card
 * with a 40pt header row (code icon, language, copy button), like CUI's
 * code-block component; the code lines sit below it inside the padding. */
#define YAMD_CODE_HEADER_HEIGHT 40.0
#define YAMD_CODE_PAD_X 16.0
#define YAMD_CODE_PAD_Y 14.0
#define YAMD_CODE_GAP 12.0
#define YAMD_CODE_RADIUS 8.0
/* Glyph box the header language label is drawn at (interface size, not code). */
#define YAMD_CODE_HEADER_FONT 13.0

/* Quote / GitHub Alert callout metrics shared by layout, screen rendering and
 * PDF export. A plain quote is body text inside 10pt top/bottom padding. A
 * GitHub Alert (FR-MD-017) adds a 26pt header strip above the body holding a
 * 14pt icon and its title ("Note", "Tip", ...), with the same 24pt left indent
 * as the body text. */
#define YAMD_QUOTE_INDENT 24.0
#define YAMD_QUOTE_PAD_Y 10.0
#define YAMD_ALERT_HEADER_HEIGHT 26.0
#define YAMD_ALERT_ICON_SIZE 14.0
#define YAMD_ALERT_TITLE_FONT 14.0

struct yamd_layout_options {
    double width;       /* content width in points */
    double font_size;   /* base font size in points */
    double line_height; /* line box height as a multiple of font_size */
    /* The faces to measure with, or NULL for the reference metric. Borrowed:
     * the chain outlives the layout, and every measurement reads it, so a chain
     * must not be freed while a box tree it produced is still alive. */
    const struct yamd_font_chain *fonts;
    /* Display size of an image, in points, by the source string the document
     * wrote. Returns 1 and fills both when the size is known, 0 when it is not
     * (no file, an unreadable format, a missing callback) - in which case the
     * image contributes nothing to the line rather than a guessed rectangle.
     *
     * The answer must not depend on whether the pixels have been decoded. That
     * is the whole contract of this callback: the layout runs once when the
     * document opens, before any image has been read, and it must produce the
     * same box tree it will produce an hour later. yamd_png_probe exists so both
     * answers can be the same one - the size comes from the header, which is
     * available immediately.
     */
    int (*image_size)(void *ctx, const char *src, size_t len, double *width, double *height);
    void *image_ctx;
    /* When an image has no known size (remote URL, missing file, no callback),
     * show a small label box carrying the alt text instead of dropping it. Off
     * by default so the layout tests keep the "a picture with no size adds
     * nothing" contract; the editor turns it on so an offline document does
     * not lose the line where a remote badge used to be. */
    int image_label_fallback;
    /* The expanded state (docs/03 §3.5): when `expand_show` is set, a MARK atom
     * whose owner's range contains `expand_caret` is laid out as its source
     * bytes with the YAMD_FONT_MARK bit - visible, muted, and a place a caret
     * can stand. Everything else stays hidden, which is the rendered state. */
    size_t expand_caret;
    int expand_show;
    /* Highlight fenced code blocks whose info string names a known language.
     * On by default. A caller that shows the text first and completes colour
     * afterwards lays out with this off, then again with it on. */
    int highlight_code;
    /* Code block presentation (FR-003/004, Preferences > Markdown): show the
     * line-number gutter, and wrap long code lines at the column edge instead
     * of letting the block grow past it. Defaults: numbers on, wrap off
     * (TC-LAY-006 pins that geometry). */
    int code_line_numbers;
    int code_wrap;
    /* Lay out display math and diagram blocks through the M7 kernels (default
     * on). PDF export turns this off because its walker has no formula or
     * diagram drawing yet, keeping the previous "no box, no height" behavior
     * there rather than reserving blank space. */
    int math_diagrams;
    /* Shrink a visual block that would be taller than this (points); 0 means no
     * height limit. PDF sets it to the content height so a tall diagram or
     * formula is scaled to fit one page instead of spilling past the bottom. */
    double max_visual_height;
    /* Optional cached highlighter lookup for a fenced code block. Returns 1
     * when it made the decision for `node`: *session non-NULL is the cached
     * tokens to draw, *session NULL means highlighting is pending and the block
     * must be laid out as plain text right now. Returns 0 to fall back to the
     * synchronous scan in this file (nested blocks, direct layout callers).
     * The default NULL keeps every direct layout test deterministic. */
    int (*code_session)(void *ctx, const struct yamd_md_node *node,
                        const struct yamd_syntax_session **session);
    void *code_session_ctx;
    /* FR-MD-004: editor-view soft-break and space-run preservation. */
    int preserve_softbreak;
    int preserve_spaces;
} yamd_layout_options;

/* Width 640, size 16, line height 1.6, no font chain, no images. */
void yamd_layout_options_init(yamd_layout_options *options);

/* Raw HTML `<div align="center">` opens a centred span for the blocks that
 * follow and `</div>` closes it (the tag blocks themselves are not laid out).
 * Returns +1, -1 or 0. The lazy index asks the same question per block so a
 * viewport-sized layout centres the same blocks the whole-document layout
 * would. */
int yamd_layout_html_center_tag(const struct yamd_md_node *node);
/* Centres one laid-out block inside `width`: text lines are centred each on
 * its own width, other blocks move whole. Idempotent; used by both the column
 * layout and the lazy index after it places a block at its top. */
void yamd_layout_center_box(yamd_box *box, double width);

/* Lays out the document into a YAMD_BOX_COLUMN. Returns NULL when the document
 * or the options are missing, or when an allocation fails; the caller frees the
 * result with yamd_box_free. */
yamd_box *yamd_layout_document(const struct yamd_md_document *doc,
                               const yamd_layout_options *options);

/* The text of one laid-out line, runs concatenated, with the trailing spaces a
 * break dropped left out. Allocated with malloc; the caller frees it. Used by
 * the tests to check break positions on the text rather than on the boxes. */
char *yamd_layout_line_text(const yamd_box *line);

/* Lays out one block on its own, as if it were the only child of a column: the
 * box comes back with x = 0 and y = 0, and its margins set the way a top-level
 * block gets them. Returns 0 when *out holds a box, 1 when this block type is
 * not laid out yet, -1 on allocation failure.
 *
 * The lazy layout (core/lazy.h) needs this: it lays out the blocks near the
 * viewport and must not pay for the ones it skips. That is only sound because
 * no block's layout depends on its neighbours - the column is a stacker, not a
 * participant - which is worth keeping true as block types are added. */
/* The document is needed because the layout reads the display model, and the
 * model needs the source bytes behind every atom (core/model.h). Non-const: a
 * block whose inlines are still deferred has to be asked for them, which writes
 * into the tree - a cache fill, not an edit. */
int yamd_layout_block(struct yamd_md_document *doc, const struct yamd_md_node *node,
                      const yamd_layout_options *options, yamd_box **out);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_LAYOUT_H */
