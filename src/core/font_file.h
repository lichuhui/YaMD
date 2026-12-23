/* TrueType/OpenType face parsing (docs/06 §6.5.4, TC-LAY-003).
 *
 * A face is a font file read into a flat object: metrics, the code point to
 * glyph mapping, the family name, and the outlines. Nothing here draws; the
 * rasterizer (core/raster.h) asks for a path and fills it.
 *
 * Why parse the file instead of trusting a system API: the layout kernel must
 * produce the same numbers on every machine, and the test has to run in a
 * process with no fonts installed. A face is therefore a value, not a handle
 * into someone else's cache: it owns its bytes, and dropping it releases
 * everything.
 *
 * Supported: sfnt with TrueType outlines (`glyf`), cmap formats 4 and 12,
 * `name` family records, composite glyphs (offsets and 2x2 scale), and font
 * collections (.ttc: the first face is extracted into a standalone sfnt).
 * Not supported, and reported rather than guessed: CFF outlines (a face still
 * yields metrics and glyph ids, `yamd_face_has_outlines` says no) and cmap
 * formats other than 4 and 12.
 */
#ifndef YAMD_CORE_FONT_FILE_H
#define YAMD_CORE_FONT_FILE_H

#include <stddef.h>
#include <stdint.h>

/* A path command in font units, y up. A contour opens with a move and is
 * closed implicitly: the rasterizer adds the closing segment. Quadratics are
 * kept as they are in the file so the rasterizer chooses its own flattening
 * tolerance - converting to lines here would bake a resolution into the face. */
typedef enum yamd_path_op {
    YAMD_PATH_MOVE = 0,
    YAMD_PATH_LINE = 1,
    YAMD_PATH_QUAD = 2
} yamd_path_op;

typedef struct yamd_path_command {
    int op;      /* yamd_path_op */
    double x1;   /* end point */
    double y1;
    double cx;   /* control point, only for YAMD_PATH_QUAD */
    double cy;
} yamd_path_command;

typedef struct yamd_path {
    yamd_path_command *items;
    int count;
    int capacity;
} yamd_path;

const char *yamd_path_op_name(int op);
void yamd_path_free(yamd_path *path);

typedef enum yamd_face_status {
    YAMD_FACE_OK = 0,
    YAMD_FACE_OUT_OF_MEMORY,
    YAMD_FACE_TOO_SHORT,    /* shorter than a table directory */
    YAMD_FACE_NOT_SFNT,     /* not 0x00010000, 'true' or 'OTTO' */
    YAMD_FACE_NO_TABLE,     /* a table the face cannot work without is absent */
    YAMD_FACE_TABLE_TRUNCATED, /* a table claims bytes past the end of the file */
    YAMD_FACE_BAD_GLYPH    /* a glyph record runs off its table */
} yamd_face_status;

const char *yamd_face_status_name(yamd_face_status status);

typedef struct yamd_face yamd_face;

/* Loads a face. `bytes` is copied, so the caller keeps its buffer; passing NULL
 * or a length of 0 is a framing error, not a crash. On success *out owns a
 * face the caller frees with yamd_face_free and the return value is 0. On
 * failure *out is NULL and `status` (may be NULL) says why. */
int yamd_face_load_memory(const void *bytes, size_t len, yamd_face **out,
                          yamd_face_status *status);

/* Same, from a file. A file that cannot be read is reported as TOO_SHORT:
 * "there were no bytes to look at" is the same condition to every caller. */
int yamd_face_load_file(const char *path, yamd_face **out, yamd_face_status *status);

/* Lightweight metadata probe for font pickers: reads only the sfnt directory,
 * the first face of a collection, and the `name` table, without decoding
 * outlines. On success returns 0 and fills the UTF-8 family and style names
 * (empty when the table has no record) and whether the face carries TrueType
 * `glyf` outlines (the renderer cannot draw CFF-only faces). Returns -1 when
 * the file is not a readable usable sfnt. */
int yamd_face_probe_file(const char *path, char *family, size_t family_cap, char *style,
                         size_t style_cap, int *has_outlines);

void yamd_face_free(yamd_face *face);

/* The original font file bytes the face was loaded from, borrowed for the
 * lifetime of the face. PDF export embeds the file as FontFile2; the pointer
 * is NULL and the length 0 only for an invalid face. */
const unsigned char *yamd_face_bytes(const yamd_face *face);
size_t yamd_face_bytes_len(const yamd_face *face);

/* Em square in font units - the divisor that turns a font unit into a point. */
int yamd_face_units_per_em(const yamd_face *face);

/* Vertical metrics in font units, y up: ascent above the baseline, descent
 * below it as a positive number, and the recommended gap between lines. */
int yamd_face_ascent(const yamd_face *face);
int yamd_face_descent(const yamd_face *face);
int yamd_face_line_gap(const yamd_face *face);

/* Family name as UTF-8, or "" when the face has no `name` table or no family
 * record. The pointer belongs to the face. */
const char *yamd_face_family(const yamd_face *face);
/* Non-zero when the family name matches `name` case-insensitively - the
 * comparison the font chain uses to build a fallback list. */
int yamd_face_family_is(const yamd_face *face, const char *name);

/* Glyph count, and the glyph index for a code point (0 = .notdef, which is how
 * "this face does not have that character" is spelled in sfnt). */
int yamd_face_glyph_count(const yamd_face *face);
uint32_t yamd_face_glyph(const yamd_face *face, uint32_t cp);

/* Advance width and left side bearing in font units. A glyph index past the end
 * of `hmtx` returns the last advance the table has, which is what the format
 * says to do (`numberOfHMetrics` may be shorter than `numGlyphs`). */
int yamd_face_advance(const yamd_face *face, uint32_t gid);
int yamd_face_lsb(const yamd_face *face, uint32_t gid);

/* Non-zero when the face has TrueType outlines to rasterize. Metrics still work
 * when it does not. */
int yamd_face_has_outlines(const yamd_face *face);

/* The glyph's bounding box in font units, from the `glyf` header. Returns 0 when
 * the glyph has no outline (a space), leaving the box empty. */
int yamd_face_glyph_bounds(const yamd_face *face, uint32_t gid, double *xmin,
                           double *ymin, double *xmax, double *ymax);

/* Builds the glyph's outline into `path`, appending to whatever is there (the
 * caller starts with a zeroed path and may collect several glyphs into one).
 * Returns 0 when the path grew, 1 when the glyph has no outline (a space, or a
 * face without `glyf`), -1 on allocation failure or a malformed glyph. */
int yamd_face_outline(const yamd_face *face, uint32_t gid, yamd_path *path);

#endif /* YAMD_CORE_FONT_FILE_H */
