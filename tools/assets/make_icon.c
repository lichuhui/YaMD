/* Builds the application icons from the YaMD logo (images/logo.svg). Every
 * entry is rendered into a square canvas with the logo fitted and centred, so
 * its proportions stay intact.
 *
 * Usage:
 *   yamd_make_icon <out.ico> <logo.svg>
 *     Windows ICO with PNG entries (supported since Vista); the resource
 *     compiler embeds it as icon group 1, the id CUI's Win32 backend loads.
 *   yamd_make_icon --png-dir <dir> <logo.svg>
 *     <dir>/yamd.png (256 px, Linux desktop icon) and <dir>/yamd.iconset/
 *     containing the 10 PNGs required by `iconutil -c icns` on macOS. */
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
    yamd_image *image = yamd_svg_decode_fitted(svg, svg_len, (uint32_t)size,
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

/* Writes one PNG of `size` x `size` pixels into `path`. */
static int icon_write_png(const unsigned char *svg, size_t svg_len,
                          const char *path, int size) {
    icon_entry entry;
    FILE *out;
    int rc;

    memset(&entry, 0, sizeof entry);
    if (!icon_render(svg, svg_len, size, &entry)) return 0;
    out = fopen(path, "wb");
    if (!out) {
        free(entry.png);
        return 0;
    }
    rc = fwrite(entry.png, 1, entry.png_len, out) == entry.png_len &&
         fclose(out) == 0;
    free(entry.png);
    return rc;
}

static int icon_write_png_set(const char *dir, const char *logo_path) {
    static const struct { const char *name; int size; } k_pngs[] = {
        { "icon_16x16.png", 16 },       { "icon_16x16@2x.png", 32 },
        { "icon_32x32.png", 32 },       { "icon_32x32@2x.png", 64 },
        { "icon_128x128.png", 128 },    { "icon_128x128@2x.png", 256 },
        { "icon_256x256.png", 256 },    { "icon_256x256@2x.png", 512 },
        { "icon_512x512.png", 512 },    { "icon_512x512@2x.png", 1024 }
    };
    unsigned char *logo_svg;
    size_t logo_len = 0, i;
    char path[1024];
    int rc = 1;

    logo_svg = icon_read_file(logo_path, &logo_len);
    if (!logo_svg) {
        fprintf(stderr, "yamd_make_icon: cannot read the SVG logo\n");
        return 1;
    }
    for (i = 0; i < sizeof k_pngs / sizeof k_pngs[0]; i++) {
        snprintf(path, sizeof path, "%s/yamd.iconset/%s", dir, k_pngs[i].name);
        if (!icon_write_png(logo_svg, logo_len, path, k_pngs[i].size)) {
            fprintf(stderr, "yamd_make_icon: cannot write %s\n", path);
            goto done;
        }
    }
    snprintf(path, sizeof path, "%s/yamd.png", dir);
    if (!icon_write_png(logo_svg, logo_len, path, 256)) {
        fprintf(stderr, "yamd_make_icon: cannot write %s\n", path);
        goto done;
    }
    rc = 0;
done:
    free(logo_svg);
    return rc;
}

int main(int argc, char **argv) {
    static const int k_icon_sizes[] = { 16, 24, 32, 48, 64, 128, 256 };
    unsigned char *logo_svg = NULL;
    size_t logo_len = 0;
    icon_entry entries[7];
    size_t count = 0, i, header_size, offset;
    unsigned char header[6 + 16 * 7];
    FILE *out;
    int rc = 1;

    if (argc == 4 && strcmp(argv[1], "--png-dir") == 0)
        return icon_write_png_set(argv[2], argv[3]);
    if (argc != 3) {
        fprintf(stderr, "usage: %s <out.ico> <logo.svg>\n"
                        "       %s --png-dir <dir> <logo.svg>\n", argv[0], argv[0]);
        return 2;
    }
    memset(entries, 0, sizeof entries);
    logo_svg = icon_read_file(argv[2], &logo_len);
    if (!logo_svg) {
        fprintf(stderr, "yamd_make_icon: cannot read the SVG logo\n");
        goto done;
    }
    for (i = 0; i < sizeof k_icon_sizes / sizeof k_icon_sizes[0]; i++) {
        if (!icon_render(logo_svg, logo_len, k_icon_sizes[i], &entries[count])) {
            fprintf(stderr, "yamd_make_icon: cannot render %d px icon\n",
                    k_icon_sizes[i]);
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
    return rc;
}
