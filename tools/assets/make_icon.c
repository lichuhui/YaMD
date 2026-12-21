/* Builds the Windows application icon (ICO with PNG entries) from the square
 * YaMD logos. The small variant is used for 16/24/32 px, where the thicker
 * strokes keep the mark legible; the regular logo covers 48 px and up.
 *
 * Usage: yamd_make_icon <out.ico> <logo.svg> <logo-small.svg>
 * Entries are PNG-compressed (supported since Windows Vista); the resource
 * compiler embeds the file as icon group 1, the id CUI's Win32 backend loads
 * for the window class. */
#include "core/png.h"
#include "service/image_svg.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct icon_entry {
    int size;
    unsigned char *png;
    size_t png_len;
} icon_entry;

static unsigned char *icon_read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    unsigned char *data;
    long size;

    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)size);
    if (!data) {
        fclose(f);
        return NULL;
    }
    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len = (size_t)size;
    return data;
}

static void icon_put_u16(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
}

static void icon_put_u32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
    p[2] = (unsigned char)((v >> 16) & 0xffu);
    p[3] = (unsigned char)((v >> 24) & 0xffu);
}

static int icon_render(const unsigned char *svg, size_t svg_len, int size,
                       icon_entry *entry) {
    yamd_image *image = yamd_svg_decode_scaled(svg, svg_len, (uint32_t)size,
                                               (uint32_t)size);
    if (!image) return 0;
    if (!yamd_png_encode(image->pixels, image->width, image->height, 80,
                         &entry->png, &entry->png_len)) {
        yamd_image_free(image);
        entry->size = size;
        return entry->png_len > 0;
    }
    yamd_image_free(image);
    return 0;
}

int main(int argc, char **argv) {
    static const int k_small_sizes[] = { 16, 24, 32 };
    static const int k_logo_sizes[] = { 48, 64, 128, 256 };
    unsigned char *small_svg = NULL, *logo_svg = NULL;
    size_t small_len = 0, logo_len = 0;
    icon_entry entries[7];
    size_t count = 0, i, header_size, offset;
    unsigned char header[6 + 16 * 7];
    FILE *out;
    int rc = 1;

    if (argc != 4) {
        fprintf(stderr, "usage: %s <out.ico> <logo.svg> <logo-small.svg>\n", argv[0]);
        return 2;
    }
    memset(entries, 0, sizeof entries);
    logo_svg = icon_read_file(argv[2], &logo_len);
    small_svg = icon_read_file(argv[3], &small_len);
    if (!logo_svg || !small_svg) {
        fprintf(stderr, "yamd_make_icon: cannot read the SVG logos\n");
        goto done;
    }
    for (i = 0; i < sizeof k_small_sizes / sizeof k_small_sizes[0]; i++) {
        if (!icon_render(small_svg, small_len, k_small_sizes[i], &entries[count])) {
            fprintf(stderr, "yamd_make_icon: cannot render %d px icon\n",
                    k_small_sizes[i]);
            goto done;
        }
        count++;
    }
    for (i = 0; i < sizeof k_logo_sizes / sizeof k_logo_sizes[0]; i++) {
        if (!icon_render(logo_svg, logo_len, k_logo_sizes[i], &entries[count])) {
            fprintf(stderr, "yamd_make_icon: cannot render %d px icon\n",
                    k_logo_sizes[i]);
            goto done;
        }
        count++;
    }

    memset(header, 0, sizeof header);
    icon_put_u16(header + 0, 0);          /* reserved */
    icon_put_u16(header + 2, 1);          /* type: icon */
    icon_put_u16(header + 4, (unsigned int)count);
    header_size = 6 + 16 * count;
    offset = header_size;
    for (i = 0; i < count; i++) {
        unsigned char *e = header + 6 + 16 * i;
        e[0] = (unsigned char)(entries[i].size >= 256 ? 0 : entries[i].size);
        e[1] = (unsigned char)(entries[i].size >= 256 ? 0 : entries[i].size);
        e[2] = 0;                         /* palette size */
        e[3] = 0;                         /* reserved */
        icon_put_u16(e + 4, 1);           /* colour planes */
        icon_put_u16(e + 6, 32);          /* bits per pixel */
        icon_put_u32(e + 8, (uint32_t)entries[i].png_len);
        icon_put_u32(e + 12, (uint32_t)offset);
        offset += entries[i].png_len;
    }

    out = fopen(argv[1], "wb");
    if (!out) {
        fprintf(stderr, "yamd_make_icon: cannot write %s\n", argv[1]);
        goto done;
    }
    if (fwrite(header, 1, header_size, out) != header_size) goto write_failed;
    for (i = 0; i < count; i++) {
        if (fwrite(entries[i].png, 1, entries[i].png_len, out) != entries[i].png_len)
            goto write_failed;
    }
    rc = fclose(out) == 0 ? 0 : 1;
    out = NULL;
    goto done;

write_failed:
    fprintf(stderr, "yamd_make_icon: failed writing %s\n", argv[1]);
    if (out) fclose(out);

done:
    for (i = 0; i < count; i++) free(entries[i].png);
    free(logo_svg);
    free(small_svg);
    return rc;
}
