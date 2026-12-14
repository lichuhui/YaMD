#include "core/png.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * CRC32 and Adler-32.
 *
 * The CRC is computed bit by bit, without the usual 1 KiB table, and only over
 * the control chunks. The image data is not CRC-checked because the zlib stream
 * already ends in an Adler-32 of the decompressed bytes: that catches every
 * corruption the CRC would, and paying eight shifts per byte on a 20 MB IDAT to
 * check the same thing twice is how a decoder becomes the reason a document
 * scrolls badly. The control chunks are a few dozen bytes each, where the bit
 * loop costs nothing.
 * ------------------------------------------------------------------------- */

static uint32_t png_crc(const unsigned char *p, size_t n) {
    uint32_t c = 0xffffffffu;
    size_t i;
    int k;

    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (uint32_t)(-(int)(c & 1)));
    }
    return c ^ 0xffffffffu;
}

static uint32_t png_adler(const unsigned char *p, size_t n) {
    uint32_t a = 1, b = 0;
    size_t i;

    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static uint32_t png_be32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/* ---------------------------------------------------------------------------
 * Inflate (RFC 1951), zlib wrapper (RFC 1950).
 *
 * Counting decoder rather than a table of codes: `count[len]` says how many
 * codes have each length and `symbol[]` lists them in canonical order, which is
 * how a length and a code turn into a symbol with two comparisons per bit. This
 * is the puff shape. A code table would be faster and would also be the place
 * where a malformed stream stops being an error and starts being memory the
 * decoder reads.
 * ------------------------------------------------------------------------- */

typedef struct png_bits {
    const unsigned char *data;
    size_t len;
    size_t pos;
    uint32_t buf;
    int count;
    int error;
} png_bits;

typedef struct png_huff {
    short count[16];
    short symbol[288];
} png_huff;

typedef struct png_out {
    unsigned char *data;
    size_t len;
    size_t cap;
} png_out;

static int png_bits_get(png_bits *br, int need) {
    uint32_t val = br->buf;

    while (br->count < need) {
        if (br->pos >= br->len) {
            br->error = 1;
            return -1;
        }
        val |= (uint32_t)br->data[br->pos++] << br->count;
        br->count += 8;
    }
    br->buf = val >> need;
    br->count -= need;
    return (int)(val & ((1u << need) - 1u));
}

/* 0 for a complete code, > 0 for an incomplete one, < 0 for an over-subscribed
 * one - which is not a code at all. The distinction is the only way to tell
 * "this stream is short" from "this stream is lying". */
static int png_huff_build(png_huff *h, const short *length, int n) {
    short offs[16];
    int symbol, len, left;

    for (len = 0; len <= 15; len++) h->count[len] = 0;
    for (symbol = 0; symbol < n; symbol++) h->count[length[symbol]]++;
    if (h->count[0] == n) return 0;
    left = 1;
    for (len = 1; len <= 15; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return left;
    }
    offs[1] = 0;
    for (len = 1; len < 15; len++) offs[len + 1] = (short)(offs[len] + h->count[len]);
    for (symbol = 0; symbol < n; symbol++) {
        if (length[symbol] != 0) h->symbol[offs[length[symbol]]++] = (short)symbol;
    }
    return left;
}

static int png_huff_decode(png_bits *br, const png_huff *h) {
    int len, code = 0, first = 0, index = 0;

    for (len = 1; len <= 15; len++) {
        int bit = png_bits_get(br, 1);
        if (bit < 0) return -1;
        code |= bit;
        if (code - first < h->count[len]) return h->symbol[index + (code - first)];
        index += h->count[len];
        first = (first + h->count[len]) << 1;
        code <<= 1;
    }
    return -1;
}

static int png_out_byte(png_out *o, unsigned char b) {
    if (o->len >= o->cap) return -1;
    o->data[o->len++] = b;
    return 0;
}

static const short png_len_base[29] = { 3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short png_len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                         2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short png_dist_base[30] = { 1,    2,    3,    4,    5,    7,     9,     13,    17,    25,
                                         33,   49,   65,   97,   129,  193,   257,   385,   513,   769,
                                         1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short png_dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                          6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int png_inflate_codes(png_bits *br, png_out *out, const png_huff *lit, const png_huff *dist) {
    for (;;) {
        int sym = png_huff_decode(br, lit);
        unsigned length;
        int dsym;

        if (sym < 0) return -1;
        if (sym < 256) {
            if (png_out_byte(out, (unsigned char)sym)) return -1;
            continue;
        }
        if (sym == 256) return 0;
        sym -= 257;
        if (sym >= 29) return -1;
        {
            int extra = png_bits_get(br, png_len_extra[sym]);
            if (extra < 0) return -1;
            length = (unsigned)(png_len_base[sym] + extra);
        }
        dsym = png_huff_decode(br, dist);
        if (dsym < 0 || dsym >= 30) return -1;
        {
            int extra = png_bits_get(br, png_dist_extra[dsym]);
            unsigned d;
            unsigned k;

            if (extra < 0) return -1;
            d = (unsigned)(png_dist_base[dsym] + extra);
            /* A distance past the start of the output would read whatever the
             * allocator left before the buffer, so it is an error - and it is the
             * check that keeps a corrupt stream from becoming a crash. */
            if (d > out->len) return -1;
            if (length > out->cap - out->len) return -1;
            /* Byte by byte on purpose: a distance shorter than the length is how
             * a run repeats, and memcpy on overlapping ranges is undefined. */
            for (k = 0; k < length; k++) {
                out->data[out->len] = out->data[out->len - d];
                out->len++;
            }
        }
    }
}

static int png_inflate_fixed(png_bits *br, png_out *out) {
    png_huff lit, dist;
    short lengths[288];
    int i;

    for (i = 0; i < 144; i++) lengths[i] = 8;
    for (; i < 256; i++) lengths[i] = 9;
    for (; i < 280; i++) lengths[i] = 7;
    for (; i < 288; i++) lengths[i] = 8;
    if (png_huff_build(&lit, lengths, 288) != 0) return -1;
    /* The fixed distance code is five bits wide, so it has 32 code words and
     * only 30 symbols: 30 and 31 are defined and illegal, which is different
     * from absent. Building 30 would leave a code space that is two slots short
     * of complete and reject every stream that uses it. */
    for (i = 0; i < 32; i++) lengths[i] = 5;
    if (png_huff_build(&dist, lengths, 32) != 0) return -1;
    return png_inflate_codes(br, out, &lit, &dist);
}

static int png_inflate_dynamic(png_bits *br, png_out *out) {
    static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    short lengths[320];
    png_huff lencode, lit, dist;
    int hlit, hdist, hclen;
    int i;
    int total;

    hlit = png_bits_get(br, 5);
    hdist = png_bits_get(br, 5);
    hclen = png_bits_get(br, 4);
    if (hlit < 0 || hdist < 0 || hclen < 0) return -1;
    hlit += 257;
    hdist += 1;
    hclen += 4;
    /* 286 and 32 are the counts the format allows; a stream that asks for more
     * symbols than exist is not decodable, whatever its tables say. */
    if (hlit > 286 || hdist > 32) return -1;
    for (i = 0; i < 19; i++) lengths[i] = 0;
    for (i = 0; i < hclen; i++) {
        int v = png_bits_get(br, 3);
        if (v < 0) return -1;
        lengths[order[i]] = (short)v;
    }
    if (png_huff_build(&lencode, lengths, 19) != 0) return -1;

    total = hlit + hdist;
    for (i = 0; i < total;) {
        int sym = png_huff_decode(br, &lencode);
        if (sym < 0) return -1;
        if (sym < 16) {
            lengths[i++] = (short)sym;
        } else {
            int repeat, value = 0;
            if (sym == 16) {
                if (i == 0) return -1; /* nothing to repeat */
                value = lengths[i - 1];
                repeat = png_bits_get(br, 2);
                if (repeat < 0) return -1;
                repeat += 3;
            } else if (sym == 17) {
                repeat = png_bits_get(br, 3);
                if (repeat < 0) return -1;
                repeat += 3;
            } else {
                repeat = png_bits_get(br, 7);
                if (repeat < 0) return -1;
                repeat += 11;
            }
            if (i + repeat > total) return -1;
            while (repeat-- > 0) lengths[i++] = (short)value;
        }
    }
    /* 256 is the end-of-block symbol: a table without it would read the whole
     * stream as literals and then run out. */
    if (lengths[256] == 0) return -1;
    /* `left` is what the code space has left over: zero for a complete code,
     * positive for an incomplete one, negative for an over-subscribed one.
     *
     * An incomplete code is legitimate in exactly one shape - a single symbol of
     * length one - which is how a distance table with one entry is spelled, and
     * how a literal table that never uses 256 comes out. Every other incomplete
     * table leaves codes that decode to nothing, so the stream is lying about its
     * own lengths rather than being short.
     *
     * Testing "the table uses all its symbols" instead would reject almost every
     * real stream, because a compressed table leaves most of the 288 symbols at
     * length zero by design. */
    {
        int left = png_huff_build(&lit, lengths, hlit);
        if (left < 0 || (left > 0 && lit.count[0] + lit.count[1] != hlit)) return -1;
        left = png_huff_build(&dist, lengths + hlit, hdist);
        if (left < 0 || (left > 0 && dist.count[0] + dist.count[1] != hdist)) return -1;
    }
    return png_inflate_codes(br, out, &lit, &dist);
}

static int png_inflate_stored(png_bits *br, png_out *out) {
    unsigned len, nlen;
    unsigned k;

    /* Discard the rest of the current byte: a stored block starts on a byte
     * boundary, which is the one place the bit stream is allowed to be padded. */
    br->buf = 0;
    br->count = 0;
    if (br->pos + 4 > br->len) return -1;
    len = (unsigned)br->data[br->pos] | ((unsigned)br->data[br->pos + 1] << 8);
    nlen = (unsigned)br->data[br->pos + 2] | ((unsigned)br->data[br->pos + 3] << 8);
    br->pos += 4;
    if ((len ^ 0xffffu) != nlen) return -1;
    if ((size_t)len > br->len - br->pos) return -1;
    if ((size_t)len > out->cap - out->len) return -1;
    for (k = 0; k < len; k++) out->data[out->len++] = br->data[br->pos + k];
    br->pos += len;
    return 0;
}

/* Decompresses a zlib stream into exactly `expect` bytes. Exactly: a stream that
 * produces more or fewer has a wrong size in its PNG header, and a partial row
 * would be a picture whose bottom rows are whatever the allocator gave us. */
static int png_inflate_zlib(const unsigned char *src, size_t len, unsigned char *dst, size_t expect) {
    png_bits br;
    png_out out;
    int cmf, flg;

    if (len < 6) return -1;
    cmf = src[0];
    flg = src[1];
    if ((cmf & 0x0f) != 8) return -1;       /* deflate only */
    if (((cmf << 8) | flg) % 31 != 0) return -1;
    if (flg & 0x20) return -1;              /* a preset dictionary we do not have */
    if (((cmf >> 4) & 0x0f) > 7) return -1; /* window larger than 32 KiB */

    memset(&br, 0, sizeof br);
    br.data = src;
    br.len = len - 4; /* the trailing Adler-32 is not part of the stream */
    br.pos = 2;
    out.data = dst;
    out.len = 0;
    out.cap = expect;

    for (;;) {
        int last = png_bits_get(&br, 1);
        int type = png_bits_get(&br, 2);
        int rc;

        if (last < 0 || type < 0) return -1;
        if (type == 0) rc = png_inflate_stored(&br, &out);
        else if (type == 1) rc = png_inflate_fixed(&br, &out);
        else if (type == 2) rc = png_inflate_dynamic(&br, &out);
        else return -1;
        if (rc) return -1;
        if (last) break;
    }
    if (out.len != expect) return -1;
    if (png_adler(dst, expect) != png_be32(src + len - 4)) return -1;
    return 0;
}

/* ---------------------------------------------------------------------------
 * Row filters (PNG 9.2). Undone in place, left to right, because `Sub` and
 * `Average` refer to bytes this pass has already fixed up.
 * ------------------------------------------------------------------------- */

static int png_paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;

    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

static int png_unfilter(unsigned char *row, const unsigned char *prev, size_t n, size_t bpp, int type) {
    size_t i;

    switch (type) {
    case 0:
        return 0;
    case 1:
        for (i = bpp; i < n; i++) row[i] = (unsigned char)(row[i] + row[i - bpp]);
        return 0;
    case 2:
        for (i = 0; i < n; i++) row[i] = (unsigned char)(row[i] + prev[i]);
        return 0;
    case 3:
        for (i = 0; i < n; i++) {
            int left = i >= bpp ? row[i - bpp] : 0;
            row[i] = (unsigned char)(row[i] + ((left + prev[i]) >> 1));
        }
        return 0;
    case 4:
        for (i = 0; i < n; i++) {
            int left = i >= bpp ? row[i - bpp] : 0;
            int up_left = i >= bpp ? prev[i - bpp] : 0;
            row[i] = (unsigned char)(row[i] + png_paeth(left, prev[i], up_left));
        }
        return 0;
    default:
        return -1;
    }
}

/* ---------------------------------------------------------------------------
 * Pixels: every input shape becomes RGBA8.
 * ------------------------------------------------------------------------- */

typedef struct png_source {
    unsigned char palette[256 * 3];
    unsigned char alpha[256];
    unsigned char key[3]; /* tRNS colour for colour types 0 and 2 */
    int has_palette;
    int has_alpha;
    int has_key;
    int key_gray;
    yamd_png_info info;
    int channels;
} png_source;

static int png_channels(int color_type) {
    switch (color_type) {
    case 0: return 1;
    case 2: return 3;
    case 3: return 1;
    case 4: return 2;
    case 6: return 4;
    default: return 0;
    }
}

/* Reads one sample at index `i` of a scanline. A 16-bit sample keeps its high
 * byte: the low byte is below what a display can show, and folding it into the
 * high one would be a brightness change nobody asked for. */
static unsigned png_sample(const unsigned char *row, size_t i, int depth) {
    switch (depth) {
    case 1:
    case 2:
    case 4: {
        unsigned per_byte = 8u / (unsigned)depth;
        unsigned shift = 8u - (unsigned)depth * ((unsigned)i % per_byte + 1u);
        return ((unsigned)row[i / per_byte] >> shift) & ((1u << depth) - 1u);
    }
    case 8:
        return row[i];
    default:
        return (unsigned)row[i * 2];
    }
}

static void png_write_pixel(const png_source *src, const unsigned char *row, size_t i, size_t index,
                            unsigned char *out) {
    unsigned char *p = out + index * 4;
    const yamd_png_info *info = &src->info;

    switch (info->color_type) {
    case 0: {
        unsigned v = png_sample(row, i, info->bit_depth);
        if (info->bit_depth < 8) {
            /* The maximum of a 1/2/4-bit sample is 1/3/15, not 255: scaling by
             * 255 over (2^depth - 1) is what makes a 1-bit image black and white
             * instead of black and near-black. */
            v = v * 255u / ((1u << info->bit_depth) - 1u);
        }
        p[0] = p[1] = p[2] = (unsigned char)v;
        p[3] = src->has_key && (unsigned char)v == src->key[0] ? 0 : 255;
        return;
    }
    case 2: {
        unsigned char r = row[i * 3], g = row[i * 3 + 1], b = row[i * 3 + 2];
        p[0] = r;
        p[1] = g;
        p[2] = b;
        p[3] = src->has_key && r == src->key[0] && g == src->key[1] && b == src->key[2] ? 0 : 255;
        return;
    }
    case 3: {
        unsigned idx = png_sample(row, i, info->bit_depth);
        p[0] = src->palette[idx * 3];
        p[1] = src->palette[idx * 3 + 1];
        p[2] = src->palette[idx * 3 + 2];
        p[3] = src->has_alpha ? src->alpha[idx] : 255;
        return;
    }
    case 4:
        p[0] = p[1] = p[2] = row[i * 2];
        p[3] = row[i * 2 + 1];
        return;
    default:
        p[0] = row[i * 4];
        p[1] = row[i * 4 + 1];
        p[2] = row[i * 4 + 2];
        p[3] = row[i * 4 + 3];
        return;
    }
}

/* The seven Adam7 passes, as (x0, y0, dx, dy). A non-interlaced image is this
 * table's first row with steps of one, which is why there is one row loop and
 * not two. */
static const uint32_t png_adam7_x0[7] = { 0, 4, 0, 2, 0, 1, 0 };
static const uint32_t png_adam7_y0[7] = { 0, 0, 4, 0, 2, 0, 1 };
static const uint32_t png_adam7_dx[7] = { 8, 8, 4, 4, 2, 2, 1 };
static const uint32_t png_adam7_dy[7] = { 8, 8, 8, 4, 4, 2, 2 };

static uint32_t png_pass_size(uint32_t total, uint32_t origin, uint32_t step) {
    if (total <= origin) return 0;
    return (total - origin + step - 1) / step;
}

/* Decodes one pass. `raw` holds every scanline of every pass back to back, each
 * behind its filter byte; `cursor` is where this pass starts and is advanced
 * past exactly the rows consumed, so a stream that ends early is noticed rather
 * than read past. */
static int png_decode_rows(const png_source *src, unsigned char *raw, size_t raw_len, size_t *cursor,
                           unsigned char *out, uint32_t w, uint32_t h, uint32_t x0, uint32_t y0,
                           uint32_t dx, uint32_t dy) {
    size_t bpp = (size_t)(src->channels * src->info.bit_depth + 7) / 8;
    size_t rowbytes = ((size_t)w * (size_t)src->channels * (size_t)src->info.bit_depth + 7) / 8;
    unsigned char *zero;
    unsigned char *prev;
    uint32_t r;
    size_t i;

    if (bpp == 0) bpp = 1;
    if (w == 0 || h == 0) return 0;

    /* Before the first row, "the row above" is all zeros - PNG 9.2 says so, and
     * pointing `prev` at the row being decoded instead would double every `Up`
     * and `Paeth` byte of the top row. */
    zero = (unsigned char *)calloc(rowbytes ? rowbytes : 1, 1);
    if (!zero) return -1;
    prev = zero;

    for (r = 0; r < h; r++) {
        unsigned char *row;
        int filter;

        if (*cursor + 1 + rowbytes > raw_len) {
            free(zero);
            return -1;
        }
        filter = raw[*cursor];
        row = raw + *cursor + 1;
        if (png_unfilter(row, prev, rowbytes, bpp, filter)) {
            free(zero);
            return -1;
        }
        prev = row;
        for (i = 0; i < w; i++) {
            size_t px = (size_t)(y0 + r * dy) * src->info.width + (x0 + (uint32_t)i * dx);
            png_write_pixel(src, row, i, px, out);
        }
        *cursor += 1 + rowbytes;
    }
    free(zero);
    return 0;
}

static int png_valid_depth(int color_type, int depth) {
    switch (color_type) {
    case 0: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    case 2: return depth == 8 || depth == 16;
    case 3: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
    case 4: return depth == 8 || depth == 16;
    case 6: return depth == 8 || depth == 16;
    default: return 0;
    }
}

static int png_parse_ihdr(const unsigned char *body, yamd_png_info *info) {
    uint32_t w = png_be32(body);
    uint32_t h = png_be32(body + 4);

    if (w == 0 || h == 0) return -1;
    if (w > 0x7fffffffu || h > 0x7fffffffu) return -1;
    info->width = w;
    info->height = h;
    info->bit_depth = body[8];
    info->color_type = body[9];
    if (!png_valid_depth(info->color_type, info->bit_depth)) return -1;
    if (body[10] != 0) return -1; /* compression method */
    if (body[11] != 0) return -1; /* filter method */
    if (body[12] > 1) return -1;
    info->interlaced = body[12];
    return 0;
}

yamd_png_error yamd_png_probe(const unsigned char *data, size_t len, yamd_png_info *out) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    yamd_png_info info;

    if (!data || len < 8 || memcmp(data, sig, 8) != 0) return YAMD_PNG_ERR_SIGNATURE;
    /* IHDR is required to be the first chunk, so a probe that only wants a size
     * reads 33 bytes and stops - no chunk walk, no allocation. That is what makes
     * it safe to call on the thread that draws. */
    if (len < 33) return YAMD_PNG_ERR_TRUNCATED;
    if (png_be32(data + 8) != 13) return YAMD_PNG_ERR_CHUNK;
    if (memcmp(data + 12, "IHDR", 4) != 0) return YAMD_PNG_ERR_CHUNK;
    if (png_crc(data + 12, 17) != png_be32(data + 29)) return YAMD_PNG_ERR_CHUNK;
    memset(&info, 0, sizeof info);
    if (png_parse_ihdr(data + 16, &info)) return YAMD_PNG_ERR_HEADER;
    if (out) *out = info;
    return YAMD_PNG_OK;
}

yamd_image *yamd_png_decode(const unsigned char *data, size_t len, yamd_png_error *error) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    png_source src;
    unsigned char *raw = NULL;
    unsigned char *compressed = NULL;
    size_t compressed_len = 0;
    size_t compressed_cap = 0;
    size_t pos;
    size_t expect = 0;
    yamd_image *image = NULL;
    yamd_png_error err = YAMD_PNG_OK;
    int saw_ihdr = 0;
    int saw_iend = 0;

    if (error) *error = YAMD_PNG_OK;
    if (!data || len < 8 || memcmp(data, sig, 8) != 0) {
        if (error) *error = YAMD_PNG_ERR_SIGNATURE;
        return NULL;
    }

    memset(&src, 0, sizeof src);
    memset(src.alpha, 255, sizeof src.alpha);

    pos = 8;
    while (pos + 12 <= len) {
        uint32_t clen = png_be32(data + pos);
        const unsigned char *type = data + pos + 4;
        const unsigned char *body = data + pos + 8;

        if (clen > 0x7fffffffu) { err = YAMD_PNG_ERR_CHUNK; goto done; }
        if ((size_t)clen > len - pos - 12) { err = YAMD_PNG_ERR_TRUNCATED; goto done; }

        if (memcmp(type, "IHDR", 4) == 0) {
            if (saw_ihdr || clen != 13) { err = YAMD_PNG_ERR_CHUNK; goto done; }
            if (png_crc(type, 4 + clen) != png_be32(body + clen)) { err = YAMD_PNG_ERR_CHUNK; goto done; }
            if (png_parse_ihdr(body, &src.info)) { err = YAMD_PNG_ERR_HEADER; goto done; }
            src.channels = png_channels(src.info.color_type);
            saw_ihdr = 1;
        } else if (memcmp(type, "PLTE", 4) == 0) {
            if (clen % 3 != 0 || clen == 0 || clen > 256 * 3) { err = YAMD_PNG_ERR_CHUNK; goto done; }
            if (png_crc(type, 4 + clen) != png_be32(body + clen)) { err = YAMD_PNG_ERR_CHUNK; goto done; }
            memcpy(src.palette, body, clen);
            src.has_palette = 1;
        } else if (memcmp(type, "tRNS", 4) == 0) {
            /* One chunk, three meanings, chosen by the colour type that came
             * before it: a palette opacity per entry, or a single colour that
             * means "the background". Both are transparency the format allows,
             * and ignoring either turns a transparent picture opaque. */
            if (src.info.color_type == 3) {
                if (clen > 256) { err = YAMD_PNG_ERR_CHUNK; goto done; }
                memcpy(src.alpha, body, clen);
                src.has_alpha = 1;
            } else if (src.info.color_type == 0 && clen >= 2) {
                src.key[0] = body[1]; /* high byte of the 16-bit sample */
                src.key_gray = 1;
                src.has_key = 1;
            } else if (src.info.color_type == 2 && clen >= 6) {
                src.key[0] = body[1];
                src.key[1] = body[3];
                src.key[2] = body[5];
                src.has_key = 1;
            }
        } else if (memcmp(type, "IDAT", 4) == 0) {
            if (compressed_len + clen > compressed_cap) {
                size_t cap = compressed_cap ? compressed_cap : 4096;
                unsigned char *grown;
                while (cap < compressed_len + (size_t)clen) cap *= 2;
                grown = (unsigned char *)realloc(compressed, cap);
                if (!grown) { err = YAMD_PNG_ERR_MEMORY; goto done; }
                compressed = grown;
                compressed_cap = cap;
            }
            memcpy(compressed + compressed_len, body, clen);
            compressed_len += (size_t)clen;
        } else if (memcmp(type, "IEND", 4) == 0) {
            saw_iend = 1;
            break;
        }
        /* Every other chunk is skipped: a decoder that rejected unknown chunks
         * would fail on every image an editor has touched. */
        pos += 12 + (size_t)clen;
    }

    if (!saw_ihdr) { err = YAMD_PNG_ERR_CHUNK; goto done; }
    if (!saw_iend) { err = YAMD_PNG_ERR_TRUNCATED; goto done; }
    if (src.info.color_type == 3 && !src.has_palette) { err = YAMD_PNG_ERR_HEADER; goto done; }
    if (compressed_len == 0) { err = YAMD_PNG_ERR_TRUNCATED; goto done; }

    /* The decompressed size is a function of the header, not of the stream: rows
     * of ceil(w * channels * depth / 8) bytes, each behind one filter byte. */
    if (src.info.interlaced) {
        int p;
        for (p = 0; p < 7; p++) {
            uint32_t pw = png_pass_size(src.info.width, png_adam7_x0[p], png_adam7_dx[p]);
            uint32_t ph = png_pass_size(src.info.height, png_adam7_y0[p], png_adam7_dy[p]);
            size_t prb;
            if (!pw || !ph) continue;
            prb = ((size_t)pw * (size_t)src.channels * (size_t)src.info.bit_depth + 7) / 8;
            expect += (size_t)ph * (prb + 1);
        }
    } else {
        size_t rowbytes = ((size_t)src.info.width * (size_t)src.channels *
                           (size_t)src.info.bit_depth + 7) / 8;
        expect = (size_t)src.info.height * (rowbytes + 1);
    }
    if (expect == 0) { err = YAMD_PNG_ERR_HEADER; goto done; }

    raw = (unsigned char *)malloc(expect);
    if (!raw) { err = YAMD_PNG_ERR_MEMORY; goto done; }
    if (png_inflate_zlib(compressed, compressed_len, raw, expect)) {
        err = YAMD_PNG_ERR_COMPRESSED;
        goto done;
    }
    /* Free early: the compressed bytes are the largest thing here and holding
     * them while the pixels decode doubles the peak for no reason. */
    free(compressed);
    compressed = NULL;

    image = (yamd_image *)calloc(1, sizeof *image);
    if (!image) { err = YAMD_PNG_ERR_MEMORY; goto done; }
    image->width = src.info.width;
    image->height = src.info.height;
    image->pixels = (unsigned char *)calloc((size_t)src.info.width * (size_t)src.info.height, 4);
    if (!image->pixels) { err = YAMD_PNG_ERR_MEMORY; goto done; }

    {
        size_t cursor = 0;
        if (src.info.interlaced) {
            int p;
            for (p = 0; p < 7; p++) {
                uint32_t pw = png_pass_size(src.info.width, png_adam7_x0[p], png_adam7_dx[p]);
                uint32_t ph = png_pass_size(src.info.height, png_adam7_y0[p], png_adam7_dy[p]);
                if (!pw || !ph) continue;
                if (png_decode_rows(&src, raw, expect, &cursor, image->pixels, pw, ph, png_adam7_x0[p],
                                    png_adam7_y0[p], png_adam7_dx[p], png_adam7_dy[p])) {
                    err = YAMD_PNG_ERR_FILTER;
                    goto done;
                }
            }
        } else if (png_decode_rows(&src, raw, expect, &cursor, image->pixels, src.info.width,
                                   src.info.height, 0, 0, 1, 1)) {
            err = YAMD_PNG_ERR_FILTER;
            goto done;
        }
        /* Not one byte left over: the header said how many rows there are, and a
         * stream with more is a stream whose rows do not line up. */
        if (cursor != expect) { err = YAMD_PNG_ERR_COMPRESSED; goto done; }
    }

done:
    free(raw);
    free(compressed);
    if (err != YAMD_PNG_OK) {
        if (error) *error = err;
        yamd_image_free(image);
        return NULL;
    }
    return image;
}

void yamd_image_free(yamd_image *image) {
    if (!image) return;
    free(image->pixels);
    free(image);
}

unsigned char yamd_image_at(const yamd_image *image, uint32_t x, uint32_t y, int channel) {
    if (!image || !image->pixels) return 0;
    if (x >= image->width || y >= image->height) return 0;
    if (channel < 0 || channel > 3) return 0;
    return image->pixels[((size_t)y * image->width + x) * 4 + (size_t)channel];
}
