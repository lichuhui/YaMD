#include "core/inflate.h"

#include <stdlib.h>
#include <string.h>

#define INF_MAXBITS 15
#define INF_MAX_INPUT_BITS ((size_t)-1 / 8u)
#define INF_MAX_OUTPUT (256u * 1024u * 1024u)

typedef struct inf_bits {
    const unsigned char *in;
    size_t len;
    size_t bitpos;
    int err;
} inf_bits;

typedef struct inf_huff {
    short count[INF_MAXBITS + 1];
    short symbol[288];
} inf_huff;

typedef struct inf_out {
    unsigned char *data;
    size_t len;
    size_t cap;
} inf_out;

static unsigned inf_get(inf_bits *b, int n) {
    unsigned v = 0;
    int i;
    if (n == 0 || b->err) return 0;
    if (b->bitpos + (size_t)n > b->len * 8u) {
        b->err = 1;
        return 0;
    }
    for (i = 0; i < n; i++) {
        unsigned byte = b->in[b->bitpos >> 3];
        v |= ((byte >> (b->bitpos & 7u)) & 1u) << i;
        b->bitpos++;
    }
    return v;
}

static int inf_huff_build(inf_huff *h, const unsigned char *lengths, int n) {
    int offs[INF_MAXBITS + 1];
    int i, len, left = 1;
    memset(h, 0, sizeof *h);
    for (i = 0; i < n; i++) {
        if (lengths[i] > INF_MAXBITS) return 0;
        h->count[lengths[i]]++;
    }
    for (len = 1; len <= INF_MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return 0;
    }
    offs[1] = 0;
    for (len = 1; len < INF_MAXBITS; len++) offs[len + 1] = offs[len] + h->count[len];
    for (i = 0; i < n; i++) {
        if (lengths[i] != 0) {
            int idx = offs[lengths[i]]++;
            if (idx < 0 || idx >= (int)(sizeof h->symbol / sizeof h->symbol[0])) return 0;
            h->symbol[idx] = (short)i;
        }
    }
    return 1;
}

static int inf_huff_decode(inf_bits *b, const inf_huff *h) {
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len <= INF_MAXBITS; len++) {
        int count;
        code |= (int)inf_get(b, 1);
        if (b->err) return -1;
        count = h->count[len];
        if (code < first + count) {
            int pos = index + (code - first);
            if (pos < 0 || pos >= (int)(sizeof h->symbol / sizeof h->symbol[0])) return -1;
            return h->symbol[pos];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    b->err = 1;
    return -1;
}

static int inf_out_grow(inf_out *o, size_t need) {
    size_t cap;
    unsigned char *grown;
    if (need <= o->cap) return 1;
    if (need > INF_MAX_OUTPUT) return 0;
    cap = o->cap ? o->cap : 256;
    while (cap < need) {
        if (cap > INF_MAX_OUTPUT / 2u) {
            cap = INF_MAX_OUTPUT;
            break;
        }
        cap *= 2;
    }
    grown = (unsigned char *)realloc(o->data, cap);
    if (!grown) return 0;
    o->data = grown;
    o->cap = cap;
    return 1;
}

static int inf_out_byte(inf_out *o, unsigned char c) {
    if (!inf_out_grow(o, o->len + 1)) return 0;
    o->data[o->len++] = c;
    return 1;
}

static int inf_fixed(inf_huff *lit, inf_huff *dist) {
    unsigned char ll[288], dl[32];
    int i;
    for (i = 0; i < 144; i++) ll[i] = 8;
    for (; i < 256; i++) ll[i] = 9;
    for (; i < 280; i++) ll[i] = 7;
    for (; i < 288; i++) ll[i] = 8;
    for (i = 0; i < 32; i++) dl[i] = 5;
    return inf_huff_build(lit, ll, 288) && inf_huff_build(dist, dl, 32);
}

static int inf_dynamic(inf_bits *b, inf_huff *lit, inf_huff *dist) {
    static const int k_order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5,
                                    11, 4, 12, 3, 13, 2, 14, 1, 15};
    unsigned char clen[19], lengths[320];
    inf_huff clh;
    int nlen, ndist, ncode, i, n = 0, total;
    nlen = (int)inf_get(b, 5) + 257;
    ndist = (int)inf_get(b, 5) + 1;
    ncode = (int)inf_get(b, 4) + 4;
    if (b->err || nlen > 286 || ndist > 30) return 0;
    memset(clen, 0, sizeof clen);
    for (i = 0; i < ncode; i++) clen[k_order[i]] = (unsigned char)inf_get(b, 3);
    if (b->err || !inf_huff_build(&clh, clen, 19)) return 0;
    total = nlen + ndist;
    memset(lengths, 0, sizeof lengths);
    while (n < total) {
        int sym = inf_huff_decode(b, &clh);
        int rep, prev;
        if (sym < 0) return 0;
        if (sym < 16) {
            lengths[n++] = (unsigned char)sym;
            continue;
        }
        if (sym == 16) {
            if (n == 0) return 0;
            rep = (int)inf_get(b, 2) + 3;
            prev = lengths[n - 1];
            if (n + rep > total) return 0;
            while (rep-- > 0) lengths[n++] = (unsigned char)prev;
        } else if (sym == 17) {
            rep = (int)inf_get(b, 3) + 3;
            if (n + rep > total) return 0;
            while (rep-- > 0) lengths[n++] = 0;
        } else if (sym == 18) {
            rep = (int)inf_get(b, 7) + 11;
            if (n + rep > total) return 0;
            while (rep-- > 0) lengths[n++] = 0;
        } else {
            return 0;
        }
        if (b->err) return 0;
    }
    if (lengths[256] == 0) return 0;
    return inf_huff_build(lit, lengths, nlen) && inf_huff_build(dist, lengths + nlen, ndist);
}

static int inf_codes(inf_bits *b, const inf_huff *lit, const inf_huff *dist, inf_out *out) {
    static const unsigned short k_len_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27,
        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const unsigned char k_len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                  2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short k_dist_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
        6145, 8193, 12289, 16385, 24577};
    static const unsigned char k_dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                                   6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12,
                                                   13, 13};
    for (;;) {
        int sym = inf_huff_decode(b, lit);
        if (sym < 0) return 0;
        if (sym < 256) {
            if (!inf_out_byte(out, (unsigned char)sym)) return 0;
        } else if (sym == 256) {
            return 1;
        } else {
            int li = sym - 257, dsym, len, distance, i;
            if (li < 0 || li >= 29) return 0;
            len = k_len_base[li] + (int)inf_get(b, k_len_extra[li]);
            dsym = inf_huff_decode(b, dist);
            if (dsym < 0 || dsym >= 30 || b->err) return 0;
            distance = k_dist_base[dsym] + (int)inf_get(b, k_dist_extra[dsym]);
            if (b->err || distance <= 0 || (size_t)distance > out->len) return 0;
            if (!inf_out_grow(out, out->len + (size_t)len)) return 0;
            for (i = 0; i < len; i++) {
                unsigned char c = out->data[out->len - (size_t)distance];
                out->data[out->len++] = c;
            }
        }
    }
}

int yamd_inflate_raw(const unsigned char *in, size_t len, unsigned char **out, size_t *out_len) {
    inf_bits b;
    inf_out o;
    int final = 0, ok = 1;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!in || !out || !out_len || len > INF_MAX_INPUT_BITS) return 0;
    memset(&b, 0, sizeof b);
    b.in = in;
    b.len = len;
    memset(&o, 0, sizeof o);
    do {
        int type;
        final = (int)inf_get(&b, 1);
        type = (int)inf_get(&b, 2);
        if (b.err) {
            ok = 0;
            break;
        }
        if (type == 0) {
            unsigned n, nn;
            size_t i;
            b.bitpos = (b.bitpos + 7u) & ~(size_t)7u;
            if (b.bitpos + 32u > b.len * 8u) {
                ok = 0;
                break;
            }
            n = inf_get(&b, 16);
            nn = inf_get(&b, 16);
            if (b.err || ((n ^ 0xffffu) & 0xffffu) != (nn & 0xffffu)) {
                ok = 0;
                break;
            }
            if (b.bitpos + (size_t)n * 8u > b.len * 8u) {
                ok = 0;
                break;
            }
            if (!inf_out_grow(&o, o.len + n)) {
                ok = 0;
                break;
            }
            for (i = 0; i < n; i++) o.data[o.len++] = (unsigned char)inf_get(&b, 8);
            if (b.err) {
                ok = 0;
                break;
            }
        } else if (type == 1 || type == 2) {
            inf_huff lit, dist;
            int built;
            if (type == 1)
                built = inf_fixed(&lit, &dist);
            else
                built = inf_dynamic(&b, &lit, &dist);
            if (!built || b.err || !inf_codes(&b, &lit, &dist, &o)) {
                ok = 0;
                break;
            }
        } else {
            ok = 0;
            break;
        }
    } while (!final);
    if (!ok) {
        free(o.data);
        return 0;
    }
    if (!inf_out_grow(&o, o.len + 1)) {
        free(o.data);
        return 0;
    }
    o.data[o.len] = 0;
    *out = o.data;
    *out_len = o.len;
    return 1;
}
