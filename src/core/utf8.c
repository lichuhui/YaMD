#include "core/utf8.h"

#include <string.h>

int yamd_utf8_decode(const char *s, size_t len, size_t i, uint32_t *cp) {
    const unsigned char *p = (const unsigned char *)s;
    unsigned char c;
    uint32_t v;
    int need, k;

    if (i >= len) return 0;
    c = p[i];
    if (c < 0x80) {
        if (cp) *cp = c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0) { v = c & 0x1Fu; need = 1; }
    else if ((c & 0xF0) == 0xE0) { v = c & 0x0Fu; need = 2; }
    else if ((c & 0xF8) == 0xF0) { v = c & 0x07u; need = 3; }
    else return 0;

    if (i + (size_t)need >= len + 0 && i + (size_t)need > len - 1) return 0;
    if (i + (size_t)need >= len) return 0;
    for (k = 1; k <= need; k++) {
        unsigned char cc = p[i + (size_t)k];
        if ((cc & 0xC0) != 0x80) return 0;
        v = (v << 6) | (cc & 0x3Fu);
    }
    /* Reject overlong forms, surrogates and values above the Unicode maximum. */
    if (need == 1 && v < 0x80) return 0;
    if (need == 2 && v < 0x800) return 0;
    if (need == 3 && v < 0x10000) return 0;
    if (v > 0x10FFFF) return 0;
    if (v >= 0xD800 && v <= 0xDFFF) return 0;
    if (cp) *cp = v;
    return need + 1;
}

int yamd_utf8_prev(const char *s, size_t len, size_t i) {
    size_t start;
    int n;
    if (i == 0 || i > len) return 0;
    start = i - 1;
    while (start > 0 && ((unsigned char)s[start] & 0xC0) == 0x80) start--;
    n = yamd_utf8_decode(s, len, start, NULL);
    if (n > 0 && start + (size_t)n == i) return n;
    return 1;
}

int yamd_utf8_valid(const char *s, size_t len) {
    const unsigned char *p = (const unsigned char *)s;
    size_t i = 0;
    while (i < len) {
        /* Eight bytes at a time while they are ASCII, which a Markdown file
         * mostly is: the byte-at-a-time decode below is a function call, two
         * range checks and a branch per character, and on the 10 MB document
         * that is 30 ms of the open (TC-LAY-014). A word whose high bits are
         * all clear holds eight bytes below 0x80 and nothing else. Bytes are
         * bytes, so a non-ASCII character ends the fast path and the slow one
         * takes over from that byte - the validation itself is unchanged. */
        while (i + 8 <= len) {
            uint64_t word;
            memcpy(&word, p + i, sizeof word);
            if (word & UINT64_C(0x8080808080808080)) break;
            i += 8;
        }
        if (i >= len) break;
        if (p[i] < 0x80) {
            i++;
            continue;
        }
        {
            /* Same acceptance rules as yamd_utf8_decode, inlined so CJK text
             * does not pay a cross-translation-unit call per code point. */
            unsigned char c = p[i];
            uint32_t v;
            if ((c & 0xE0) == 0xC0) {
                unsigned char c1;
                if (i + 1 >= len) return 0;
                c1 = p[i + 1];
                if ((c1 & 0xC0) != 0x80) return 0;
                v = ((uint32_t)(c & 0x1Fu) << 6) | (c1 & 0x3Fu);
                if (v < 0x80) return 0;
                i += 2;
            } else if ((c & 0xF0) == 0xE0) {
                unsigned char c1, c2;
                if (i + 2 >= len) return 0;
                c1 = p[i + 1]; c2 = p[i + 2];
                if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80) return 0;
                v = ((uint32_t)(c & 0x0Fu) << 12) | ((uint32_t)(c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
                if (v < 0x800 || (v >= 0xD800 && v <= 0xDFFF)) return 0;
                i += 3;
            } else if ((c & 0xF8) == 0xF0) {
                unsigned char c1, c2, c3;
                if (i + 3 >= len) return 0;
                c1 = p[i + 1]; c2 = p[i + 2]; c3 = p[i + 3];
                if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 || (c3 & 0xC0) != 0x80) return 0;
                v = ((uint32_t)(c & 0x07u) << 18) | ((uint32_t)(c1 & 0x3Fu) << 12) |
                    ((uint32_t)(c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
                if (v < 0x10000 || v > 0x10FFFF) return 0;
                i += 4;
            } else return 0;
        }
    }
    return 1;
}

int yamd_utf8_encode(uint32_t cp, char *out, size_t cap, size_t *used) {
    size_t at = used ? *used : 0;
    int n;
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    if (cp < 0x80) n = 1;
    else if (cp < 0x800) n = 2;
    else if (cp < 0x10000) n = 3;
    else n = 4;
    if (at + (size_t)n >= cap) return 0;
    switch (n) {
    case 1:
        out[at] = (char)cp;
        break;
    case 2:
        out[at] = (char)(0xC0 | (cp >> 6));
        out[at + 1] = (char)(0x80 | (cp & 0x3F));
        break;
    case 3:
        out[at] = (char)(0xE0 | (cp >> 12));
        out[at + 1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[at + 2] = (char)(0x80 | (cp & 0x3F));
        break;
    default:
        out[at] = (char)(0xF0 | (cp >> 18));
        out[at + 1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[at + 2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[at + 3] = (char)(0x80 | (cp & 0x3F));
        break;
    }
    if (used) *used = at + (size_t)n;
    return n;
}

size_t yamd_utf8_count(const char *s, size_t len) {
    size_t i = 0, count = 0;
    while (i < len) {
        int n = yamd_utf8_decode(s, len, i, NULL);
        i += (size_t)(n > 0 ? n : 1);
        count++;
    }
    return count;
}

size_t yamd_utf8_line_start(const char *s, size_t len, int index) {
    size_t i = 0;
    int line = 0;
    if (index <= 0) return 0;
    while (i < len) {
        if (s[i] == '\n') {
            line++;
            if (line == index) return i + 1;
        }
        i++;
    }
    return len;
}
