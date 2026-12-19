#include "core/zlib.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct zout {
    unsigned char *data;
    size_t len;
    size_t cap;
    int fail;
} zout;

static void zout_init(zout *b) {
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    b->fail = 0;
}

static void zout_free(zout *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    b->fail = 0;
}

static int zout_reserve(zout *b, size_t extra) {
    if (b->fail) return 0;
    if (extra > SIZE_MAX - b->len) {
        b->fail = 1;
        return 0;
    }
    if (b->len + extra > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        unsigned char *grown;
        while (cap < b->len + extra) {
            if (cap > SIZE_MAX / 2) {
                cap = b->len + extra;
                break;
            }
            cap *= 2;
        }
        grown = (unsigned char *)realloc(b->data, cap);
        if (!grown) {
            b->fail = 1;
            return 0;
        }
        b->data = grown;
        b->cap = cap;
    }
    return 1;
}

static void zout_u8(zout *b, unsigned v) {
    if (zout_reserve(b, 1)) b->data[b->len++] = (unsigned char)(v & 0xFFu);
}

static void zout_be32(zout *b, uint32_t v) {
    if (!zout_reserve(b, 4)) return;
    b->data[b->len++] = (unsigned char)((v >> 24) & 0xFFu);
    b->data[b->len++] = (unsigned char)((v >> 16) & 0xFFu);
    b->data[b->len++] = (unsigned char)((v >> 8) & 0xFFu);
    b->data[b->len++] = (unsigned char)(v & 0xFFu);
}

static void zout_bytes(zout *b, const unsigned char *p, size_t n) {
    if (!n) return;
    if (!zout_reserve(b, n)) return;
    memcpy(b->data + b->len, p, n);
    b->len += n;
}

static uint32_t zlib_adler32(const unsigned char *p, size_t n) {
    uint32_t a = 1, b = 0;
    size_t i;
    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

/* Zlib stream of stored (uncompressed) DEFLATE blocks. */
static void zlib_stored(const unsigned char *raw, size_t len, zout *out) {
    size_t pos = 0;
    uint32_t adler = zlib_adler32(raw, len);
    zout_u8(out, 0x78);
    zout_u8(out, 0x01);
    do {
        size_t chunk = len - pos;
        unsigned nlen;
        if (chunk > 65535) chunk = 65535;
        nlen = (unsigned)(~chunk) & 0xFFFFu;
        zout_u8(out, pos + chunk == len ? 1u : 0u);
        zout_u8(out, (unsigned)(chunk & 0xFFu));
        zout_u8(out, (unsigned)((chunk >> 8) & 0xFFu));
        zout_u8(out, nlen & 0xFFu);
        zout_u8(out, (nlen >> 8) & 0xFFu);
        zout_bytes(out, raw + pos, chunk);
        pos += chunk;
    } while (pos < len);
    zout_be32(out, adler);
}

typedef struct zbits {
    zout *out;
    uint32_t buf;
    int count;
} zbits;

static void zbits_put(zbits *w, unsigned value, int nbits) {
    if (nbits <= 0) return;
    w->buf |= (uint32_t)(value & ((1u << nbits) - 1u)) << w->count;
    w->count += nbits;
    while (w->count >= 8) {
        zout_u8(w->out, w->buf & 0xFFu);
        w->buf >>= 8;
        w->count -= 8;
    }
}

static void zbits_flush(zbits *w) {
    if (w->count > 0) {
        zout_u8(w->out, w->buf & 0xFFu);
        w->buf = 0;
        w->count = 0;
    }
}

/* Deflate transmits a Huffman code most-significant bit first, while the bit
 * writer above packs the least-significant bit of its value first; reversing
 * the canonical code turns one convention into the other. */
static unsigned zlib_rev_bits(unsigned code, int len) {
    unsigned r = 0;
    while (len-- > 0) {
        r = (r << 1) | (code & 1u);
        code >>= 1;
    }
    return r;
}

static void zlib_put_fixed(zbits *w, int sym) {
    unsigned code;
    int len;
    if (sym <= 143) {
        code = 0x30u + (unsigned)sym;
        len = 8;
    } else if (sym <= 255) {
        code = 0x190u + (unsigned)(sym - 144);
        len = 9;
    } else if (sym <= 279) {
        code = (unsigned)(sym - 256);
        len = 7;
    } else {
        code = 0xC0u + (unsigned)(sym - 280);
        len = 8;
    }
    zbits_put(w, zlib_rev_bits(code, len), len);
}

static const int k_len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,
                                   15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                   67, 83, 99, 115, 131, 163, 195, 227, 258};
static const int k_len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                    1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                    4, 4, 4, 4, 5, 5, 5, 5, 0};
static const int k_dist_base[30] = {1,     2,     3,     4,     5,     7,     9,
                                    13,    17,    25,    33,    49,    65,    97,
                                    129,   193,   257,   385,   513,   769,   1025,
                                    1537,  2049,  3073,  4097,  6145,  8193,  12289,
                                    16385, 24577};
static const int k_dist_extra[30] = {0, 0, 0, 0, 1, 1, 2,  2,  3,  3,  4,  4,  5,  5,  6,
                                     6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

#define ZLIB_ENC_WINDOW 32768
#define ZLIB_ENC_HASH 32768

static unsigned zlib_hash3(const unsigned char *p) {
    return (((unsigned)p[0] << 10) ^ ((unsigned)p[1] << 5) ^ (unsigned)p[2]) &
           (ZLIB_ENC_HASH - 1u);
}

/* Zlib stream of one fixed-Huffman block with greedy LZ77 matches. */
static int zlib_fixed(const unsigned char *raw, size_t len, int effort, zout *out) {
    int *head = (int *)malloc(ZLIB_ENC_HASH * sizeof *head);
    int *prev = (int *)malloc(ZLIB_ENC_WINDOW * sizeof *prev);
    zbits w;
    size_t pos = 0;
    int chain_limit = 16 + effort;
    uint32_t adler = zlib_adler32(raw, len);

    if (!head || !prev) {
        free(head);
        free(prev);
        return 0;
    }
    memset(head, 0xFF, ZLIB_ENC_HASH * sizeof *head);
    memset(prev, 0xFF, ZLIB_ENC_WINDOW * sizeof *prev);
    zout_u8(out, 0x78);
    zout_u8(out, 0x9C);
    w.out = out;
    w.buf = 0;
    w.count = 0;
    /* BFINAL=1, BTYPE=01 (fixed Huffman): bits 1, 1, 0 in stream order. */
    zbits_put(&w, 3u, 3);
    while (pos < len) {
        int best_len = 0;
        int best_dist = 0;
        if (pos + 2 < len) {
            unsigned h = zlib_hash3(raw + pos);
            int cand = head[h];
            int chain = chain_limit;
            size_t max_len = len - pos;
            if (max_len > 258) max_len = 258;
            while (cand >= 0 && pos - (size_t)cand <= ZLIB_ENC_WINDOW && chain-- > 0) {
                size_t dist = pos - (size_t)cand;
                if (raw[(size_t)cand + (size_t)best_len] == raw[pos + (size_t)best_len]) {
                    size_t m = 0;
                    while (m < max_len && raw[(size_t)cand + m] == raw[pos + m]) m++;
                    if ((int)m > best_len) {
                        best_len = (int)m;
                        best_dist = (int)dist;
                        if (m == max_len) break;
                    }
                }
                cand = prev[(size_t)cand & (ZLIB_ENC_WINDOW - 1u)];
            }
        }
        if (best_len >= 3) {
            int i = 28;
            int j = 29;
            int k;
            while (i > 0 && best_len < k_len_base[i]) i--;
            zlib_put_fixed(&w, 257 + i);
            zbits_put(&w, (unsigned)(best_len - k_len_base[i]), k_len_extra[i]);
            while (j > 0 && best_dist < k_dist_base[j]) j--;
            zbits_put(&w, zlib_rev_bits((unsigned)j, 5), 5);
            zbits_put(&w, (unsigned)(best_dist - k_dist_base[j]), k_dist_extra[j]);
            for (k = 0; k < best_len; k++) {
                size_t at = pos + (size_t)k;
                if (at + 2 < len) {
                    unsigned h = zlib_hash3(raw + at);
                    prev[at & (ZLIB_ENC_WINDOW - 1u)] = head[h];
                    head[h] = (int)at;
                }
            }
            pos += (size_t)best_len;
        } else {
            zlib_put_fixed(&w, raw[pos]);
            if (pos + 2 < len) {
                unsigned h = zlib_hash3(raw + pos);
                prev[pos & (ZLIB_ENC_WINDOW - 1u)] = head[h];
                head[h] = (int)pos;
            }
            pos++;
        }
    }
    zlib_put_fixed(&w, 256);
    zbits_flush(&w);
    zout_be32(out, adler);
    free(head);
    free(prev);
    return !out->fail;
}

int yamd_zlib_compress(const unsigned char *raw, size_t len, int effort,
                       unsigned char **out, size_t *out_len) {
    zout z;
    int ok;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len || (!raw && len > 0)) return -1;
    if (effort < 0) effort = 0;
    if (effort > 100) effort = 100;
    zout_init(&z);
    {
        const unsigned char *src = raw ? raw : (const unsigned char *)"";
        if (effort == 0) {
            zlib_stored(src, len, &z);
            ok = !z.fail;
        } else {
            ok = zlib_fixed(src, len, effort, &z);
        }
    }
    if (!ok || z.fail || !z.data) {
        zout_free(&z);
        return -1;
    }
    *out = z.data;
    *out_len = z.len;
    return 0;
}
