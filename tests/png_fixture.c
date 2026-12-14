#include "png_fixture.h"

#include <stdlib.h>
#include <string.h>

typedef struct png_buf {
    unsigned char *data;
    size_t len;
    size_t cap;
    int failed;
} png_buf;

static int buf_reserve(png_buf *b, size_t extra) {
    if (b->failed) return 0;
    if (b->len + extra > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        unsigned char *grown;
        while (cap < b->len + extra) cap *= 2;
        grown = (unsigned char *)realloc(b->data, cap);
        if (!grown) {
            b->failed = 1;
            return 0;
        }
        b->data = grown;
        b->cap = cap;
    }
    return 1;
}

static void buf_u8(png_buf *b, unsigned v) {
    if (!buf_reserve(b, 1)) return;
    b->data[b->len++] = (unsigned char)v;
}

/* deflate's stored-block header is the one place in this file that is
 * little-endian: every length in the PNG container is big-endian, and a fixture
 * that wrote these two fields the same way produces a stream no decoder should
 * accept. */
static void buf_u16le(png_buf *b, unsigned v) {
    buf_u8(b, v & 0xffu);
    buf_u8(b, (v >> 8) & 0xffu);
}

static void buf_u32(png_buf *b, uint32_t v) {
    buf_u8(b, (v >> 24) & 0xffu);
    buf_u8(b, (v >> 16) & 0xffu);
    buf_u8(b, (v >> 8) & 0xffu);
    buf_u8(b, v & 0xffu);
}

static void buf_bytes(png_buf *b, const unsigned char *p, size_t n) {
    if (!n || !buf_reserve(b, n)) return;
    memcpy(b->data + b->len, p, n);
    b->len += n;
}

static uint32_t fixture_crc(const unsigned char *p, size_t n) {
    uint32_t c = 0xffffffffu;
    size_t i;
    int k;

    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (uint32_t)(-(int)(c & 1)));
    }
    return c ^ 0xffffffffu;
}

static uint32_t fixture_adler(const unsigned char *p, size_t n) {
    uint32_t a = 1, b = 0;
    size_t i;

    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static int fixture_paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;

    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

unsigned char *png_fixture_filter(const unsigned char *rows, size_t rowbytes, uint32_t height,
                                  size_t bpp, const int *filters, size_t *out_len) {
    unsigned char *out = (unsigned char *)malloc((rowbytes + 1) * height);
    unsigned char *zero = (unsigned char *)calloc(rowbytes ? rowbytes : 1, 1);
    uint32_t r;
    size_t i;

    if (!out || !zero) {
        free(out);
        free(zero);
        return NULL;
    }
    for (r = 0; r < height; r++) {
        const unsigned char *row = rows + (size_t)r * rowbytes;
        const unsigned char *prev = r ? rows + (size_t)(r - 1) * rowbytes : zero;
        unsigned char *dst = out + (size_t)r * (rowbytes + 1);
        int type = filters ? filters[r] : 0;

        dst[0] = (unsigned char)type;
        for (i = 0; i < rowbytes; i++) {
            /* `bpp` is the byte distance to the pixel on the left, which is what
             * Sub and Paeth predict from. One byte works for a grayscale image
             * and is wrong for every other kind, which is the sort of bug this
             * parameter exists to keep out of the test. */
            int left = i >= bpp ? row[i - bpp] : 0;
            int up_left = i >= bpp ? prev[i - bpp] : 0;
            unsigned char predicted;

            switch (type) {
            case 0: predicted = 0; break;
            case 1: predicted = (unsigned char)left; break;
            case 2: predicted = prev[i]; break;
            case 3: predicted = (unsigned char)((left + prev[i]) >> 1); break;
            default: predicted = (unsigned char)fixture_paeth(left, prev[i], up_left); break;
            }
            dst[i + 1] = (unsigned char)(row[i] - predicted);
        }
    }
    free(zero);
    if (out_len) *out_len = (rowbytes + 1) * height;
    return out;
}

/* ---------------------------------------------------------------------------
 * The three framings.
 * ------------------------------------------------------------------------- */

typedef struct fixture_bits {
    png_buf *out;
    uint32_t acc;
    int count;
} fixture_bits;

static void bits_put(fixture_bits *w, uint32_t v, int n) {
    w->acc |= (v & ((1u << n) - 1u)) << w->count;
    w->count += n;
    while (w->count >= 8) {
        buf_u8(w->out, w->acc & 0xffu);
        w->acc >>= 8;
        w->count -= 8;
    }
}

static void bits_flush(fixture_bits *w) {
    if (w->count > 0) {
        buf_u8(w->out, w->acc & 0xffu);
        w->acc = 0;
        w->count = 0;
    }
}

static uint32_t bits_reverse(uint32_t v, int n) {
    uint32_t r = 0;
    int i;

    for (i = 0; i < n; i++) {
        r = (r << 1) | (v & 1u);
        v >>= 1;
    }
    return r;
}

/* RFC 1951 3.2.6: the fixed code, literals only. Symbols outside the alphabet
 * this fixture carries would need a length/distance pair, and a picture made of
 * three tones needs none - which keeps the test about the decoder's bit reader
 * and not about a compressor. */
/* RFC 1951 3.2.6: the fixed code, literals only. A picture made of three tones
 * needs no length/distance pair, which keeps the test about the decoder's bit
 * reader and not about a compressor. */
static int fixed_symbol(unsigned char b, unsigned *code, int *len) {
    if (b <= 143) {
        *code = 0x30u + (unsigned)b;
        *len = 8;
        return 1;
    }
    *code = 0x190u + ((unsigned)b - 144u);
    *len = 9;
    return 1;
}

static void stored_stream(png_buf *z, const unsigned char *raw, size_t len) {
    size_t pos = 0;

    do {
        size_t chunk = len - pos;
        int last;
        if (chunk > 65535u) chunk = 65535u;
        last = pos + chunk == len;
        buf_u8(z, last ? 1 : 0);
        buf_u16le(z, (unsigned)chunk);
        buf_u16le(z, (unsigned)(chunk ^ 0xffffu));
        buf_bytes(z, raw + pos, chunk);
        pos += chunk;
    } while (pos < len);
}

static void fixed_stream(png_buf *z, const unsigned char *raw, size_t len) {
    fixture_bits w;
    size_t i;

    memset(&w, 0, sizeof w);
    w.out = z;
    bits_put(&w, 1, 1); /* BFINAL */
    bits_put(&w, 1, 2); /* BTYPE = fixed */
    for (i = 0; i < len; i++) {
        unsigned code = 0;
        int n = 0;
        fixed_symbol(raw[i], &code, &n);
        bits_put(&w, bits_reverse(code, n), n);
    }
    bits_put(&w, 0, 7); /* symbol 256, seven zero bits */
    bits_flush(&w);
}

/* The dynamic block's tables, spelled out rather than derived from frequencies.
 *
 * Five symbols: three tones, the zero byte every row's filter uses, and the end
 * marker. Lengths {0:3, 'B':3, 'G':2, 'R':2, end:2} sum to one, so it is a
 * complete code, and the long runs of zero code lengths are what make 17 and 18
 * appear - a fixture that never emits them leaves the run-length half of the
 * format untested.
 *
 * Canonical codes are assigned by (length, symbol):
 *   two bits:  'G'(71) 00,  'R'(82) 01,  end(256) 10
 *   three bits: 0(0) 110,  'B'(66) 111
 *
 * The code-length table is {0:3, 1:3, 2:2, 3:3, 17:2, 18:3}, also complete
 * (2/4 + 4/8 = 1), with codes: 2 -> 00, 17 -> 01, 0 -> 100, 1 -> 101,
 * 3 -> 110, 18 -> 111.
 */
static const unsigned char k_len_len[19] = { 3, 3, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3 };

static void put_len_code(fixture_bits *w, int symbol) {
    switch (symbol) {
    case 0: bits_put(w, bits_reverse(4, 3), 3); break;
    case 1: bits_put(w, bits_reverse(5, 3), 3); break;
    case 2: bits_put(w, bits_reverse(0, 2), 2); break;
    case 3: bits_put(w, bits_reverse(6, 3), 3); break;
    case 17: bits_put(w, bits_reverse(1, 2), 2); break;
    default: bits_put(w, bits_reverse(7, 3), 3); break; /* 18 */
    }
}

static void put_zero_run(fixture_bits *w, int count) {
    while (count >= 11) {
        int n = count > 138 ? 138 : count;
        put_len_code(w, 18);
        bits_put(w, (unsigned)(n - 11), 7);
        count -= n;
    }
    while (count >= 3) {
        int n = count > 10 ? 10 : count;
        put_len_code(w, 17);
        bits_put(w, (unsigned)(n - 3), 3);
        count -= n;
    }
    while (count-- > 0) put_len_code(w, 0);
}

static void dynamic_stream(png_buf *z, const unsigned char *raw, size_t len) {
    static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    fixture_bits w;
    size_t i;

    memset(&w, 0, sizeof w);
    w.out = z;
    bits_put(&w, 1, 1);       /* BFINAL */
    bits_put(&w, 2, 2);       /* BTYPE = dynamic */
    bits_put(&w, 257 - 257, 5);
    bits_put(&w, 1 - 1, 5);
    bits_put(&w, 19 - 4, 4);

    for (i = 0; i < 19; i++) bits_put(&w, k_len_len[order[i]], 3);

    /* The literal code lengths, symbol 0 upward. */
    put_len_code(&w, 3);           /* 0: the filter byte of every row */
    put_zero_run(&w, 65);          /* 1..65 */
    put_len_code(&w, 3);           /* 66 = 'B' */
    put_zero_run(&w, 4);           /* 67..70 */
    put_len_code(&w, 2);           /* 71 = 'G' */
    put_zero_run(&w, 10);          /* 72..81 */
    put_len_code(&w, 2);           /* 82 = 'R' */
    put_zero_run(&w, 173);         /* 83..255 */
    put_len_code(&w, 2);           /* 256 = end of block */
    put_len_code(&w, 1);           /* 257: the single distance code */

    /* Canonical order: 'G' 00, 'R' 01, end 10, zero 110, 'B' 111. */
    for (i = 0; i < len; i++) {
        unsigned code;
        int n;
        switch (raw[i]) {
        case 'G': code = 0; n = 2; break;
        case 'R': code = 1; n = 2; break;
        case 0: code = 6; n = 3; break;
        default: code = 7; n = 3; break; /* 'B' */
        }
        bits_put(&w, bits_reverse(code, n), n);
    }
    bits_put(&w, bits_reverse(2, 2), 2); /* end of block */
    bits_flush(&w);
}

/* The tables above carry four literal symbols, so the data may only contain
 * those and the zero filter byte. Anything else is a fixture mistake, and the
 * generator returns NULL rather than emit a stream the decoder would rightly
 * refuse. */
static int dynamic_letters_ok(const unsigned char *raw, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        if (raw[i] != 0 && raw[i] != 'B' && raw[i] != 'G' && raw[i] != 'R') return 0;
    }
    return 1;
}

static void chunk(png_buf *file, const char *type, const unsigned char *body, size_t len) {
    buf_u32(file, (uint32_t)len);
    buf_bytes(file, (const unsigned char *)type, 4);
    if (len) buf_bytes(file, body, len);
    {
        /* The CRC covers the type and the body, which are contiguous in `file`. */
        uint32_t crc = fixture_crc(file->data + file->len - 4 - len, len + 4);
        buf_u32(file, crc);
    }
}

unsigned char *png_fixture_header_only(uint32_t width, uint32_t height, int bit_depth, int color_type,
                                       size_t *out_len) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    png_buf file;
    unsigned char ihdr[13];

    memset(&file, 0, sizeof file);
    ihdr[0] = (unsigned char)(width >> 24);
    ihdr[1] = (unsigned char)(width >> 16);
    ihdr[2] = (unsigned char)(width >> 8);
    ihdr[3] = (unsigned char)width;
    ihdr[4] = (unsigned char)(height >> 24);
    ihdr[5] = (unsigned char)(height >> 16);
    ihdr[6] = (unsigned char)(height >> 8);
    ihdr[7] = (unsigned char)height;
    ihdr[8] = (unsigned char)bit_depth;
    ihdr[9] = (unsigned char)color_type;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;

    buf_bytes(&file, sig, 8);
    chunk(&file, "IHDR", ihdr, 13);
    chunk(&file, "IEND", NULL, 0);
    if (file.failed) {
        free(file.data);
        return NULL;
    }
    if (out_len) *out_len = file.len;
    return file.data;
}

unsigned char *png_fixture_build(uint32_t width, uint32_t height, int bit_depth, int color_type,
                                 int interlaced, const unsigned char *filtered, size_t filtered_len,
                                 int palette_entries, const unsigned char *palette, int alpha_entries,
                                 const unsigned char *alpha, png_fixture_zip zip, size_t *out_len) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    png_buf file, z;
    unsigned char ihdr[13];
    int ok = 1;

    memset(&file, 0, sizeof file);
    memset(&z, 0, sizeof z);

    if (zip != PNG_FIXTURE_ZIP_STORED && !dynamic_letters_ok(filtered, filtered_len)) return NULL;

    if (zip == PNG_FIXTURE_ZIP_STORED) stored_stream(&z, filtered, filtered_len);
    else if (zip == PNG_FIXTURE_ZIP_FIXED) fixed_stream(&z, filtered, filtered_len);
    else dynamic_stream(&z, filtered, filtered_len);
    if (z.failed) {
        free(z.data);
        return NULL;
    }

    ihdr[0] = (unsigned char)(width >> 24);
    ihdr[1] = (unsigned char)(width >> 16);
    ihdr[2] = (unsigned char)(width >> 8);
    ihdr[3] = (unsigned char)width;
    ihdr[4] = (unsigned char)(height >> 24);
    ihdr[5] = (unsigned char)(height >> 16);
    ihdr[6] = (unsigned char)(height >> 8);
    ihdr[7] = (unsigned char)height;
    ihdr[8] = (unsigned char)bit_depth;
    ihdr[9] = (unsigned char)color_type;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = (unsigned char)interlaced;

    buf_bytes(&file, sig, 8);
    chunk(&file, "IHDR", ihdr, 13);
    if (palette_entries > 0) chunk(&file, "PLTE", palette, (size_t)palette_entries * 3);
    if (alpha_entries > 0) chunk(&file, "tRNS", alpha, (size_t)alpha_entries);
    /* One IDAT is legal and keeps the fixture's byte layout readable. */
    {
        png_buf full;
        memset(&full, 0, sizeof full);
        buf_u8(&full, 0x78); /* CMF: deflate, 32 KiB window */
        buf_u8(&full, 0x01); /* FLG: no dictionary, check bits */
        buf_bytes(&full, z.data, z.len);
        buf_u32(&full, fixture_adler(filtered, filtered_len));
        if (full.failed) ok = 0;
        else chunk(&file, "IDAT", full.data, full.len);
        free(full.data);
    }
    chunk(&file, "IEND", NULL, 0);
    free(z.data);

    if (!ok || file.failed) {
        free(file.data);
        return NULL;
    }
    if (out_len) *out_len = file.len;
    return file.data;
}
