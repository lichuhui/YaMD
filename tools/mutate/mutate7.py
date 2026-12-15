"""Historical single-mutation helper (M3): `mutate7.py`.

    python tools/mutate/mutate7.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

TARGET = 'src/core/png.c'

muts = {
    # The checksum is the only thing standing between "the pixels decompressed"
    # and "the pixels the file promised".
    'noadler': ('    if (png_adler(dst, expect) != png_be32(src + len - 4)) return -1;',
                '    (void)png_be32(src + len - 4);'),
    # Stored-block lengths are little-endian; every other length in the file is
    # not, which is exactly why this is easy to get backwards.
    'lenswap': ('    len = (unsigned)br->data[br->pos] | ((unsigned)br->data[br->pos + 1] << 8);',
                '    len = ((unsigned)br->data[br->pos] << 8) | (unsigned)br->data[br->pos + 1];'),
    # Sub predicts from one *pixel* to the left, not one byte.
    'subone': ('        for (i = bpp; i < n; i++) row[i] = (unsigned char)(row[i] + row[i - bpp]);',
               '        for (i = bpp; i < n; i++) row[i] = (unsigned char)(row[i] + row[i - 1]);'),
    # Paeth's third neighbour is the byte above-left, not the one above.
    'paethc': ('            int up_left = i >= bpp ? prev[i - bpp] : 0;',
               '            int up_left = prev[i];'),
    # Bitmap rows grow down, font space grows up: writing the row index as is
    # turns the picture upside down.
    'flipv': ('            size_t px = (size_t)(y0 + r * dy) * src->info.width + (x0 + (uint32_t)i * dx);',
              '            size_t px = (size_t)(src->info.height - 1 - y0 - r * dy) * src->info.width + (x0 + (uint32_t)i * dx);'),
    # 16-bit samples keep their high byte.
    'low16': ('        return (unsigned)row[i * 2];',
              '        return (unsigned)row[i * 2 + 1];'),
    # A 1/2/4-bit sample's maximum is 2^depth - 1, and 255 over it is the scale.
    'depthraw': ('        if (info->bit_depth < 8) {',
                 '        if (info->bit_depth < 0) {'),
    # Palette entries past the tRNS chunk are opaque; clearing them makes the
    # rest of the palette invisible.
    'palclear': ('                memcpy(src.alpha, body, clen);\n                src.has_alpha = 1;',
                 '                memcpy(src.alpha, body, clen);\n                memset(src.alpha + clen, 0, sizeof src.alpha - clen);\n                src.has_alpha = 1;'),
    # Pass 3 starts at y = 4. The decoder reads this table twice (size and
    # decode) and stays self-consistent; the test's own table is what notices.
    'pass3': ('static const uint32_t png_adam7_y0[7] = { 0, 0, 4, 0, 2, 0, 1 };',
              'static const uint32_t png_adam7_y0[7] = { 0, 0, 0, 0, 2, 0, 1 };'),
    # Canonical decoding walks the symbol table by the size of each length group.
    'huffidx': ('        index += h->count[len];',
                '        index += 1;'),
}

MUTATIONS = {k: (TARGET, v[0], v[1]) for k, v in muts.items()}
FILES = [TARGET]

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
