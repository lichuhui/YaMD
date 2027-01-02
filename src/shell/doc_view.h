/* The reading view: a Markdown document painted into the editing canvas
 * (docs/03 §3.2, docs/06 §6.5.4).
 *
 * This is where the three layers built in M3 meet a frame: `layout` turns the
 * document into boxes, `lazy` decides which boxes a viewport needs, `render`
 * paints them onto a canvas, and the adapter hands that canvas to CUI as one
 * picture. Nothing here re-derives a geometry or a colour - every rectangle is
 * a box's, every colour is a theme token - which is what makes "the window shows
 * the document" checkable: the view's pixels must equal what `render` produces
 * for the same scroll offset.
 *
 * **The view owns no text layout of its own.** It owns the index, the scroll
 * offset, the pixel buffer and the picture handle. A document that changed is
 * detected by `yamd_doc`'s revision number, not by comparing buffers: a 10 MB
 * buffer compared every frame is the frame budget spent on "did it change".
 *
 * **A view must be freed before the `yamd_ui` it painted into.** The picture
 * belongs to that context, and CUI textures do not outlive it.
 */
#ifndef YAMD_SHELL_DOC_VIEW_H
#define YAMD_SHELL_DOC_VIEW_H

#include <stddef.h>
#include <stdint.h>

#include "core/canvas.h"
#include "core/layout.h"
#include "core/render.h"
#include "core/theme.h"
#include "shell/ui_cui.h"

struct yamd_doc;
struct yamd_font_chain;
struct yamd_image_cache;
struct yamd_lazy_doc;
struct yamd_md_document;
struct yamd_task_queue;
struct yamd_syntax_session;
struct doc_view_syntax_entry;
struct doc_view_hl_job;
struct yamd_spell;

typedef struct yamd_doc_view {
    /* The source the boxes were made from, and its parse. */
    char *source;
    size_t source_len;
    /* The document the last sync read from (borrowed; NULL for a view fed by
     * set_source). The shell's path keeps no copy of the bytes, so anything
     * that needs them after the parse - the marker expansion, the table cells -
     * asks the document. */
    const struct yamd_doc *doc;
    unsigned source_revision;
    int have_revision;
    /* The edit serial of the document the parse and index match. A sync that
     * sees exactly the next serial with an incremental edit patches the parse
     * and the index instead of re-parsing ten megabytes. */
    unsigned synced_edit_serial;
    int synced_edit_valid;
    /* The caret whose marker expansion is currently laid out: moving it off a
     * block invalidates only the blocks involved, not the whole index. */
    size_t expand_last_caret;
    int expand_have_caret;
    struct yamd_md_document *md;
    struct yamd_lazy_doc *lazy;
    /* Borrowed; the view does not own the chain or the faces in it. */
    const struct yamd_font_chain *fonts;

    yamd_theme theme;
    /* Theme files (FR-CODE-008/FR-UI-004, docs/04 §4.10.4): the directory and
     * the theme names used in light and dark mode. An empty name picks the
     * default for the kind ("github" / "night"). `theme_stamp` is a hash of
     * the three cascade files' mtimes and sizes, so an external edit reloads
     * on the next set_theme call; `theme_dirty` forces a reload after Save. */
    char theme_dir[1024];
    char theme_name_light[64];
    char theme_name_dark[64];
    unsigned long long theme_stamp;
    int theme_dirty;
    yamd_layout_options layout; /* width is overwritten on every rebuild */
    /* Strict Markdown mode (Preferences > Markdown): parse with GFM only, no
     * Typora dialect additions. Changing it drops the parse identity so the
     * next sync re-parses. */
    int md_strict;
    /* FR-MATH-002: inline `$...$` and `\(...\)` / `\[...\]` parsing in the view. */
    int md_inline_math;
    int md_math_paren;
    /* Local and cached-remote pictures: layout asks it for sizes and render
     * asks it for pixels. The view owns it and frees it before the canvas. */
    struct yamd_image_cache *images;

    /* Spell checking (FR-FIND-005): borrowed checker, whether it is on, and
     * the misspelled source spans cached for the current parse. */
    const struct yamd_spell *spell;
    int spell_enabled;
    yamd_spell_span *spell_spans;
    size_t spell_count;
    int spell_cache_valid;
    const struct yamd_spell *spell_cache_checker;
    unsigned spell_cache_revision;
    const struct yamd_md_document *spell_cache_md;

    /* Rasterized glyphs, kept across frames: a scrolled frame redraws the same
     * outlines, and reading them again is most of the frame budget
     * (core/glyph_cache.h, TC-LAY-013). */
    struct yamd_glyph_cache *glyphs;

    /* The pixels, and the picture the adapter holds them in. */
    yamd_canvas canvas;
    yamd_ui_image image;
    yamd_ui *image_ui;
    int image_w, image_h;

    /* Horizontal bands of the pixels last uploaded to `image`: a paint that
     * only changes the caret or a small span re-uploads just those bands, not
     * the whole multi-MB canvas texture. */
#define YAMD_DOC_VIEW_UPLOAD_BANDS 256
    uint64_t upload_band_hash[YAMD_DOC_VIEW_UPLOAD_BANDS];
    int upload_band_ph;
    unsigned upload_serial;
    int upload_band_valid;

    double requested_scroll; /* what the user asked for, before clamping */
    double scroll_y;         /* what is in effect */
    double viewport;
    double content_width;
    /* Preferred maximum body column width (pt, default 760). `col_left` is the
     * resolved canvas x of the column's left edge after each paint. */
    double preferred_width;
    double col_left;
    double total_height;
    double width, height;    /* the canvas rect, in points */
    int have_index;

    /* What the last paint did, for the tests and the report. `visited` is how
     * many blocks it asked about: a frame that asks the whole document whether
     * it has a box costs the document, and this is the number that says so. */
    int frames;
    int blocks;
    int laid;
    int visited;

    /* How long the last parse and the last index build took, in milliseconds.
     * The first frame's cost is these two plus the paint, and a report that
     * only knows the total cannot say which of them to fix (TC-LAY-014). */
    double parse_ms;
    double index_ms;

    /* The caret, for an editing view: its source offset, and whether it should
     * be brought into the viewport. The follow happens only when the offset
     * changed, because a wheel notch does not move the caret and must not be
     * undone by a caret that "wants to be seen". */
    size_t caret;
    size_t sel_start, sel_end;  /* the selection in source bytes; equal = none */
    /* Borrowed find-match list painted behind the text (docs/03 §3.9.8). */
    const struct yamd_text_span *match_spans;
    size_t match_count;
    /* Focus mode (F8) and typewriter mode (F9, FR-WYS-004 / FR-WYS-005). */
    int focus_mode;
    int typewriter;
    int typewriter_strict;
    int tw_active;
    size_t tw_last_caret;
    /* Which markers the layout is showing (the expanded state, docs/03 §3.5):
     * a hash of the nodes whose markers contain the caret. The index caches a
     * block's boxes, so a different set means the index has to be laid out
     * again - a screenful, not the document. */
    unsigned long long expand_sig;
    size_t followed_caret;
    int follow;
    int have_followed;

    /* Called after the blocks are painted and before the picture is handed to
     * the window, so an editing view draws its caret into the same pixels and
     * one scroll offset serves both. */
    void (*overlay)(void *user, yamd_canvas *canvas, double scale, double origin_y);
    void *overlay_user;

    /* The column a vertical move is trying to keep, and the caret it was
     * measured at: a click or a horizontal key moves the caret, and the goal
     * belongs to the caret the reader left. */
    double goal_x;
    size_t goal_caret;
    int goal_valid;

    /* Code highlighting cache and background jobs (FR-CODE-009, NFR-PERF-021).
     * One entry per fenced code block in a known language - top level or nested
     * in a quote or list - keyed by its containing top-level block index and
     * child path: either a pending chunked background job (layout draws the
     * plain text meanwhile) or a ready syntax session whose per-line spans the
     * layout callback hands to lay_code_line. A single-block incremental edit
     * updates the session from the edited line instead of re-scanning the
     * block; an edit on a pending block stops the job and updates the partial
     * session. `syntax_gen` invalidates in-flight results when the parse is
     * replaced; `syntax_tasks` is created on first use and waited on in
     * yamd_doc_view_free. Entries outside the lazy index's kept range are
     * evicted while painting so scroll history does not retain every session. */
    struct doc_view_syntax_entry *syntax_entries;
    int syntax_count;
    int syntax_cap;
    unsigned long long syntax_gen;
    int syntax_rescanned;
    int syntax_updates;
    int syntax_chunks;
    int syntax_evictions;
    double syntax_last_ms;
    struct yamd_task_queue *syntax_tasks;

    /* Top-level code block whose header chrome (language label + copy glyph)
     * the shell is replacing with its interactive controls this frame. -1 when
     * no block is being overlaid; the renderer leaves the static label and copy
     * glyph out for this index so the two layers do not print on each other. */
    int code_chrome_block;
} yamd_doc_view;

void yamd_doc_view_init(yamd_doc_view *view);
void yamd_doc_view_free(yamd_doc_view *view);

/* Replaces the source. Parses now; the index is built on the first paint,
 * because its width is the canvas's width and that is not known yet. Keeps the
 * scroll offset at 0: a different document is a different place. */
int yamd_doc_view_set_source(yamd_doc_view *view, const char *markdown, size_t len);

/* Spell checking: `spell` is borrowed and must outlive the view (or be
 * replaced before it is freed). Enabling asks the next paint to rescan the
 * visible Markdown and underline misspelled words. */
void yamd_doc_view_set_spell_checker(yamd_doc_view *view, const struct yamd_spell *spell,
                                     int enabled);
/* Forces a rescan on the next paint after the dictionary learns a word. */
void yamd_doc_view_refresh_spell(yamd_doc_view *view);
/* The misspelled word at canvas point (`x`, `y`), used by the context menu.
 * Returns 1 and fills the word and its source range and repaint range. */
int yamd_doc_view_misspelled_at(const yamd_doc_view *view, double x, double y, char *word,
                                size_t cap, size_t *start, size_t *end);

/* Re-reads the document only when its revision changed, keeping the scroll
 * offset. This is what a frame calls. */
int yamd_doc_view_sync(yamd_doc_view *view, const struct yamd_doc *doc);

/* Forgets the parse's document identity so the next sync re-parses even when
 * the new document has the same address and revision counter. Tab switches
 * swap the document behind the same app->doc; session restore starts from a
 * fresh view. */
void yamd_doc_view_invalidate(yamd_doc_view *view);

/* The faces the document is measured and drawn with. Borrowed. NULL draws the
 * surfaces and the lines but no glyphs, which is what a machine without a font
 * file gets instead of a crash. */
void yamd_doc_view_set_fonts(yamd_doc_view *view, const struct yamd_font_chain *fonts);
void yamd_doc_view_set_theme(yamd_doc_view *view, yamd_theme_kind kind);
/* Points the theme cascade at `themes_dir` and the light/dark theme names
 * (NULL/empty: the default name for that kind) and reloads the theme now.
 * Called at startup and after Preferences Save; an external change to the
 * theme files is picked up by set_theme when their stamps differ. */
void yamd_doc_view_set_theme_files(yamd_doc_view *view, const char *themes_dir,
                                   const char *light_name, const char *dark_name);
/* Preferences > Appearance / Markdown: base body font size in points, fenced
 * code syntax highlighting and strict Markdown mode. Each invalidates the
 * layout index (the parse too for strict mode) when the value changes. */
void yamd_doc_view_set_font_size(yamd_doc_view *view, double size);
double yamd_doc_view_font_size(const yamd_doc_view *view);
/* Preferred maximum body column width in points (defaults to
 * YAMD_CONTENT_WIDTH_DEFAULT = 760pt). Ignores non-positive values. On paint
 * the column width becomes min(preferred_width, canvas_width - 48), with a
 * minimum of 48pt, and `col_left` centers it inside wider canvases. */
void yamd_doc_view_set_content_width(yamd_doc_view *view, double width);
double yamd_doc_view_preferred_width(const yamd_doc_view *view);
double yamd_doc_view_column_left(const yamd_doc_view *view);
void yamd_doc_view_set_code_highlight(yamd_doc_view *view, int on);
void yamd_doc_view_set_code_line_numbers(yamd_doc_view *view, int on);
void yamd_doc_view_set_code_wrap(yamd_doc_view *view, int on);
void yamd_doc_view_set_markdown_strict(yamd_doc_view *view, int on);
void yamd_doc_view_set_md_math(yamd_doc_view *view, int inline_math, int math_paren);
void yamd_doc_view_set_preserve_breaks_spaces(yamd_doc_view *view, int preserve_softbreak,
                                              int preserve_spaces);

/* Image loading (service/image.h). The document's directory is picked up from
 * `sync()`; these let a view fed by `set_source` point at a directory, give
 * tests a temporary cache, and enable downloading remote pictures (off by
 * default, NFR-SEC-001). `image_cache()` exposes the cache so tests can inject
 * a deterministic fetcher. */
void yamd_doc_view_set_image_base_dir(yamd_doc_view *view, const char *dir);
void yamd_doc_view_set_image_cache_dir(yamd_doc_view *view, const char *dir);
void yamd_doc_view_set_remote_images(yamd_doc_view *view, int allowed);
struct yamd_image_cache *yamd_doc_view_image_cache(yamd_doc_view *view);

/* Paints the document into the rectangle (x, y, w, h) of points and returns 0,
 * or -1 when the view or the adapter is missing or the rectangle is empty. */
int yamd_doc_view_paint(yamd_doc_view *view, yamd_ui *ui, float x, float y, float w, float h);

/* Where the caret for a source offset goes, in canvas points: x from the
 * canvas' left edge, y from the top of the document (so the caller subtracts
 * its scroll offset), h the height of the run it landed in.
 *
 * Returns 0 and fills all three when the offset is inside a block that has a
 * box; 1 when the block is outside the index's kept range (the caller scrolls
 * the caret into view first); -1 when there is no index at all.
 *
 * A source offset inside a hidden marker - the stars of a bold run, a fence -
 * has no run of its own. In that case the nearest run is used, so a caret that
 * steps into a marker moves to its edge instead of vanishing.
 *
 * The horizontal position reads the run's text, so an offset inside a backslash
 * escape or an entity is counted by source bytes: on a line that spells `\*`
 * the caret can sit one character early. Nothing here re-decodes - the model
 * owns that correspondence and this layer only sees the run - so the error is
 * bounded by the number of folded characters on the line, which is zero for
 * every line that has none. */
int yamd_doc_view_caret(const yamd_doc_view *view, size_t offset, double *x, double *y, double *h);

/* FR-WYS-024 (plan D6): non-mutating column mapping for Alt+drag and
 * multi-caret placement. For 1-based source line `line`, returns in
 * *out_offset the byte offset on that line whose painted caret x is closest
 * to `target_x` (canvas points, same x as yamd_doc_view_caret). Candidates
 * are the character boundaries of the line's content only, so a short line
 * or a target past the text clamps to the content end before the line break
 * (never the next line, never the \r or \n). Modifies no view state: caret,
 * selection, goal_x and scroll are left alone.
 * Returns 0 with *out_offset filled, 1 when the line has no laid-out box to
 * measure (caller keeps its previous plan), -1 for bad arguments or no
 * index. */
int yamd_doc_view_column_offset(const yamd_doc_view *view, int line_1based, double target_x,
                                size_t *out_offset);

/* The URL of the link rendered at (`x`, `y`), in the same canvas coordinates
 * as yamd_doc_view_hit. Returns 1 and copies the destination into `out` (which
 * may be empty for a link whose URL is empty), 0 when the point is not on a
 * link's visible text. */
int yamd_doc_view_link_at(const yamd_doc_view *view, double x, double y, char *out, size_t cap);

/* The source offset a click at (`x`, `y`) means: the inverse of
 * yamd_doc_view_caret, in the same points - x from the canvas' left edge, y from
 * the top of the document (the caller adds its scroll offset).
 *
 * Resolved in the order the reader sees it: the visible block whose measured
 * span holds y, the line in it holding y, the run at x in that line, then the
 * character boundary nearest x (half a character to the right belongs to the
 * next one). A click past the end of a short line stays on that line. A click
 * that lands on no run at all - the space between two blocks - gives the block's
 * first byte, which is where the reader would start typing anyway.
 *
 * Returns 0 with *offset filled, or -1 when there is no index. */
int yamd_doc_view_hit(yamd_doc_view *view, double x, double y, size_t *offset);

/* Moves the caret one *display* line up (`dir` < 0) or down, keeping its column
 * as far as the line it lands on allows - which is the column the reader sees,
 * so a wrapped paragraph, a heading and a code block are all one step each.
 *
 * The column it keeps is remembered between steps, so walking down through a
 * short line and back up returns to where it started instead of stopping at the
 * short line's end. Any other caret movement (a click, a horizontal key, typing)
 * resets it.
 *
 * Returns 0 with *out filled, 1 when there is no line to move to (either end of
 * the document), -1 when there is no index or the caret has no box yet. */
int yamd_doc_view_move_line(yamd_doc_view *view, size_t caret, int dir, size_t *out);

/* One step of the caret through the rendered state: the next place a caret can
 * sit to the right (`dir` > 0) or to the left.
 *
 * Inside a run that is one character; across the bytes between two runs - the
 * markers the rendered state hides, `**`, `#`, a table's `|` - it is the next
 * run's edge, so a reader moving right through a bold word or across a table
 * cell does not have to press the key four times for four invisible bytes.
 *
 * Returns 0 with *out filled, 1 when there is nowhere to go (either end), -1
 * when there is no index. */
int yamd_doc_view_step(yamd_doc_view *view, size_t offset, int dir, size_t *out);

/* HOME and END: the ends of the display line the caret is on (`to_end` 0 for
 * its start). Both ends are the click's own arithmetic on that line box, so they
 * are the leftmost and rightmost places a caret can sit - past the markers the
 * rendered state hides.
 *
 * Returns 0 with *out filled, 1 when the caret is already there, -1 when there
 * is no index. */
int yamd_doc_view_move_to(yamd_doc_view *view, size_t caret, int to_end, size_t *out);

/* A page up (`dir` < 0) or down: one screenful of display lines less one, as the
 * same vertical move the arrows use - a heading, a wrapped line and a table row
 * are one step each, and the column is kept. Returns 0 with *out filled, 1 at
 * the end of the document, -1 without an index. */
int yamd_doc_view_page(yamd_doc_view *view, size_t caret, int dir, size_t *out);

/* The box of a top-level block, or NULL when it is outside the kept range. */
const yamd_box *yamd_doc_view_block_box(const yamd_doc_view *view, int index);
/* Diagram preview canvas child box for block `index` (NULL when not a
 * diagram preview or not laid out yet). */
const yamd_box *yamd_doc_view_diagram_canvas_box(const yamd_doc_view *view, int index);
/* 1 when block `index`'s laid-out diagram is a sequence diagram (has lifeline
 * actor boxes / message boxes), 0 for flowcharts or non-diagrams. */
int yamd_doc_view_diagram_is_sequence(const yamd_doc_view *view, int index);
/* Original decoded pixels for the image box at source range [src_start,
 * src_end) from the view's image cache. Returns 1 on success; pixels are
 * owned by the cache and valid until cache eviction/free. */
int yamd_doc_view_image_native_pixels(const yamd_doc_view *view, size_t src_start,
                                      size_t src_end, const unsigned char **rgba,
                                      int *width, int *height);

/* A top-level block's source range. Returns 0, or -1 when the index is out of
 * range. */
int yamd_doc_view_block_range(const yamd_doc_view *view, int index, size_t *start, size_t *end);

/* Source range [start, end) spanned by the top-level blocks intersecting the
 * current viewport band [scroll_y, scroll_y + viewport). Returns 1 with both
 * filled, 0 before the index exists or when no visible block has a range. Used
 * by "Export visible range" (FR-IO-002 / NFR-PERF-039) so the viewport, not
 * the whole document, decides what is exported. */
int yamd_doc_view_visible_range(const yamd_doc_view *view, size_t *start, size_t *end);

/* The index of the top-level block holding a source offset. Blocks tile the
 * source, so this is a binary search on their ranges - not a walk, which on a
 * 10 MB document is 118,000 steps for one caret. Returns -1 when there are no
 * blocks. */
int yamd_doc_view_block_at(const yamd_doc_view *view, size_t offset);

/* The source offset of the first visible laid-out line of the document (used by
 * Ctrl+Home: offset 0 may sit inside hidden front matter with no box). Returns
 * 1 and writes *out when found, 0 when no block box is available. */
int yamd_doc_view_start_offset(yamd_doc_view *view, size_t *out);

/* Tests whether the point (canvas-local x, document y) falls on a task
 * checkbox of a visible block; when it does, *marker_start receives the
 * offset of the `[` byte in the source and the function returns 1. */
int yamd_doc_view_checkbox_at(const yamd_doc_view *view, double x, double y, size_t *marker_start);

/* Tab's step between the cells of the table the caret is in: `dir` > 0 to the
 * start of the next cell's text, < 0 to the end of the previous one. Returns 0
 * with *out filled, 2 when there is no cell that way (the caller may add a row
 * on Tab forward), 1 when the caret is not in a table, -1 for bad arguments. */
int yamd_doc_view_table_next_cell(yamd_doc_view *view, const struct yamd_doc *doc, size_t caret,
                                  int dir, size_t *out);

/* Column-boundary hit test for dragging a table column wider or narrower
 * (FR-TBL-005). (x, doc_y) is in canvas points (x from the canvas' left edge,
 * doc_y from the top of the document). Returns 1 when the point lies within
 * `tolerance` points of the boundary after column `column` of a laid-out
 * table, filling the block index, the column on the boundary's left, the
 * table's layout width and the boundary's canvas x. Returns 0 otherwise. */
int yamd_doc_view_table_boundary(const yamd_doc_view *view, double x, double doc_y,
                                 double tolerance, int *index, int *column, double *width,
                                 double *boundary_x);

/* Image hit test for selecting a picture and starting a corner resize
 * (FR-IMG-005). (x, doc_y) is in canvas points (x from the canvas' left edge,
 * doc_y from the top of the document). Returns 1 when the point lies inside a
 * laid-out image box, filling its rectangle in canvas-local viewport points
 * (left/top from the canvas' left/top edge with the scroll subtracted, width,
 * height) and the source range of the Markdown image or `<img ...>` tag.
 * Returns 0 otherwise. */
int yamd_doc_view_image_at(const yamd_doc_view *view, double x, double doc_y, double *left,
                           double *top, double *width, double *height, size_t *src_start,
                           size_t *src_end);

/* Finds the visible image box whose source range is [src_start, src_end) and
 * fills its rectangle in canvas-local viewport points. Returns 1 when found. */
int yamd_doc_view_image_rect(const yamd_doc_view *view, size_t src_start, size_t src_end,
                             double *left, double *top, double *width, double *height);

/* Table hit test for hover controls and drag reordering. (x, doc_y) is in
 * canvas points (x from the canvas' left edge, doc_y from the top of the
 * document). Returns 1 when the point lies inside a laid-out table, filling
 * the block index, the data row (0 header, 1.. body) and column under the
 * point, and the table's rectangle in canvas-local viewport points (left/top
 * from the canvas' left/top edge with the scroll already subtracted, width,
 * height). Returns 0 otherwise. */
int yamd_doc_view_table_hit(const yamd_doc_view *view, double x, double doc_y, int *index,
                            int *row, int *col, double *left, double *top, double *width,
                            double *height);

/* Geometry of one cell of a laid-out table, by top-level block `index` and
 * data `row` (0 header, 1.. body) / `col`. The rectangle is in the same
 * canvas-local viewport points as yamd_doc_view_table_hit: left from the
 * canvas' left edge, top from its top with the scroll already subtracted.
 * Returns 1 when the cell exists. */
int yamd_doc_view_table_cell_rect(const yamd_doc_view *view, int index, int row, int col,
                                  double *left, double *top, double *width, double *height);

/* Geometry of a laid-out table block's whole rectangle in the same
 * canvas-local viewport points as yamd_doc_view_table_hit (scroll already
 * subtracted). Returns 1 when `index` is a table whose box is laid out. */
int yamd_doc_view_table_rect(const yamd_doc_view *view, int index, double *left, double *top,
                             double *width, double *height);

/* Geometry and source range of a visible diagram preview canvas (Mermaid
 * flowchart/sequence preview, both collapsed and the preview part of an
 * expanded source+preview block). left/top follow the code_block_box
 * convention: left from the canvas' left edge (DOC_VIEW_PADDING included),
 * top in document coordinates before scroll subtraction. */
typedef struct yamd_doc_view_diagram_preview {
    int index;
    size_t src_start, src_end;
    double left, top, width, height;
} yamd_doc_view_diagram_preview;

/* Fills up to `max_out` visible diagram previews in top-to-bottom block
 * order and returns how many were written (0 on NULL arguments). */
int yamd_doc_view_diagram_previews(const yamd_doc_view *view,
                                   yamd_doc_view_diagram_preview *out, int max_out);

/* Geometry of a top-level fenced code block for its hover controls
 * (FR-CODE-001/005): returns 1 when `index` is a laid-out code block, filling
 * its canvas-local document rectangle (left from the canvas' left edge, top
 * from the top of the document, width, height). Returns 0 for other blocks or
 * when the block has no box in the kept range. */
int yamd_doc_view_code_block_box(const yamd_doc_view *view, int index, double *left,
                                 double *top, double *width, double *height);

/* Finds the top-level code block under (x, doc_y) in canvas-local document
 * coordinates; same rectangle convention as code_block_box. Returns 1 when
 * the point lands inside one. */
int yamd_doc_view_code_block_at(const yamd_doc_view *view, double x, double doc_y, int *index,
                                double *left, double *top, double *width, double *height);

/* Asks the next paint to bring the caret into the viewport even though it did
 * not move (`yamd_editor_reveal` for the rendered view). */
void yamd_doc_view_reveal(yamd_doc_view *view);

/* Background code highlighting (FR-CODE-009, NFR-PERF-021): a rendered code
 * block first lays out as plain text while a worker computes its syntax
 * session; the next paint adopts the result and re-lays the block coloured.
 * `syntax_wait` waits for every submitted job and adopts the finished ones
 * (invalidating their blocks) - tests call it instead of sleeping; painting
 * calls the same poll at the start of every frame. `syntax_pending` counts
 * blocks still waiting for a session, `syntax_rescanned` is the number of
 * lines the last incremental edit re-scanned on its code block (-1 when no
 * incremental update has happened), `syntax_updates` counts those updates and
 * `syntax_last_ms` is the wall time of the most recently adopted job. */
void yamd_doc_view_syntax_wait(yamd_doc_view *view);
int yamd_doc_view_syntax_pending(const yamd_doc_view *view);
int yamd_doc_view_syntax_rescanned(const yamd_doc_view *view);
int yamd_doc_view_syntax_updates(const yamd_doc_view *view);
double yamd_doc_view_syntax_last_ms(const yamd_doc_view *view);
/* Cache diagnostics: how many blocks currently hold a session or job, how many
 * worker scan chunks have run since the parse replaced the cache, and how many
 * cached blocks have been evicted for leaving the kept range. */
int yamd_doc_view_syntax_cached(const yamd_doc_view *view);
int yamd_doc_view_syntax_chunks(const yamd_doc_view *view);
int yamd_doc_view_syntax_evictions(const yamd_doc_view *view);

/* Scrolls by `dy` points (positive is down), clamped to the document. */
int yamd_doc_view_scroll_by(yamd_doc_view *view, double dy);
int yamd_doc_view_scroll_to(yamd_doc_view *view, double y);
/* Scrolls so the block holding `offset` starts at the top of the viewport.
 * Returns -1 before the index exists (the caller retries after the next
 * paint). Used by outline and search-result jumps. */
int yamd_doc_view_scroll_to_offset(yamd_doc_view *view, size_t offset);

double yamd_doc_view_scroll_y(const yamd_doc_view *view);
double yamd_doc_view_total_height(const yamd_doc_view *view);
int yamd_doc_view_block_count(const yamd_doc_view *view);
/* How many blocks hold a box after the last paint - the lazy index's number. */
int yamd_doc_view_laid_count(const yamd_doc_view *view);
/* A block's top in document points, or 0 out of range. The pixel tests use it
 * to prove the index and the boxes agree about where a block is. */
double yamd_doc_view_block_top(const yamd_doc_view *view, int index);
/* The pixels of the last paint, for the tests. NULL before the first one. */
const yamd_canvas *yamd_doc_view_canvas(const yamd_doc_view *view);
/* How many blocks the last paint asked for a box. The lazy range is a screenful,
 * so this stays in the tens on a 10 MB document; walking it block by block is
 * how a frame stops fitting in a frame (TC-LAY-013). */
int yamd_doc_view_visited(const yamd_doc_view *view);
/* The parse and the index build of the last sync, in milliseconds. */
double yamd_doc_view_parse_ms(const yamd_doc_view *view);
double yamd_doc_view_index_ms(const yamd_doc_view *view);

/* How many times a frame had to read a glyph outline (core/glyph_cache.h).
 * Two paints of the same offset must not grow it: that is the whole point of
 * the cache, and it is a number a test can assert without a clock. */
int yamd_doc_view_glyph_misses(const yamd_doc_view *view);

#endif /* YAMD_SHELL_DOC_VIEW_H */
