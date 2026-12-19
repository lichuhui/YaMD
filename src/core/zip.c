#include "core/zip.h"

#include "core/md.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct zip_entry {
    char *name;
    size_t name_len;
    unsigned char *data;
    size_t len;
    uint32_t crc;
    uint32_t offset;
} zip_entry;

struct yamd_zip {
    zip_entry *entries;
    size_t count;
    size_t cap;
};

static uint32_t zip_crc32(const unsigned char *data, size_t len) {
    static uint32_t table[256];
    static int ready = 0;
    uint32_t crc = 0xffffffffu;
    size_t i;
    if (!ready) {
        uint32_t n;
        for (n = 0; n < 256; n++) {
            uint32_t v = n;
            int k;
            for (k = 0; k < 8; k++)
                v = (v & 1u) ? (0xedb88320u ^ (v >> 1)) : (v >> 1);
            table[n] = v;
        }
        ready = 1;
    }
    for (i = 0; i < len; i++) crc = table[(crc ^ data[i]) & 0xffu] ^ (crc >> 8);
    return crc ^ 0xffffffffu;
}

static void zip_put16(yamd_md_buf *b, unsigned value) {
    unsigned char bytes[2];
    bytes[0] = (unsigned char)(value & 0xffu);
    bytes[1] = (unsigned char)((value >> 8) & 0xffu);
    (void)yamd_md_buf_append(b, (const char *)bytes, 2);
}

static void zip_put32(yamd_md_buf *b, uint32_t value) {
    unsigned char bytes[4];
    bytes[0] = (unsigned char)(value & 0xffu);
    bytes[1] = (unsigned char)((value >> 8) & 0xffu);
    bytes[2] = (unsigned char)((value >> 16) & 0xffu);
    bytes[3] = (unsigned char)((value >> 24) & 0xffu);
    (void)yamd_md_buf_append(b, (const char *)bytes, 4);
}

yamd_zip *yamd_zip_create(void) {
    yamd_zip *zip = (yamd_zip *)calloc(1, sizeof *zip);
    return zip;
}

int yamd_zip_add(yamd_zip *zip, const char *name, const void *data, size_t len) {
    zip_entry *e;
    size_t i, name_len;
    if (!zip || !name || !name[0] || (!data && len > 0)) return 0;
    if (len > 0xffffffffu) return 0;
    name_len = strlen(name);
    if (name_len > 0xffffu) return 0;
    if (zip->count >= 65535u) return 0;
    for (i = 0; i < zip->count; i++) {
        if (zip->entries[i].name_len == name_len &&
            memcmp(zip->entries[i].name, name, name_len) == 0)
            return 0;
    }
    if (zip->count == zip->cap) {
        size_t next = zip->cap ? zip->cap * 2 : 8;
        zip_entry *grown = (zip_entry *)realloc(zip->entries, next * sizeof *grown);
        if (!grown) return 0;
        zip->entries = grown;
        zip->cap = next;
    }
    e = &zip->entries[zip->count];
    e->name = (char *)malloc(name_len + 1);
    if (!e->name) return 0;
    memcpy(e->name, name, name_len + 1);
    e->name_len = name_len;
    e->data = NULL;
    if (len) {
        e->data = (unsigned char *)malloc(len);
        if (!e->data) {
            free(e->name);
            e->name = NULL;
            return 0;
        }
        memcpy(e->data, data, len);
    }
    e->len = len;
    e->crc = zip_crc32(e->data, len);
    e->offset = 0;
    zip->count++;
    return 1;
}

int yamd_zip_finish(yamd_zip *zip, unsigned char **out, size_t *out_len) {
    yamd_md_buf b;
    size_t i, cd_offset, cd_size;
    uint32_t pos = 0;
    int ok = 1;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!zip || !out || !out_len) return 0;
    yamd_md_buf_init(&b);
    /* Local file headers and stored data; offsets are computed as we go. */
    for (i = 0; i < zip->count && ok; i++) {
        zip_entry *e = &zip->entries[i];
        size_t need = 30 + e->name_len + e->len;
        if ((size_t)pos + need > 0xffffffffu) {
            ok = 0;
            break;
        }
        e->offset = pos;
        ok = yamd_md_buf_append(&b, "PK\x03\x04", 4);
        if (ok) {
            zip_put16(&b, 20);          /* version needed */
            zip_put16(&b, 0x0800u);     /* UTF-8 names */
            zip_put16(&b, 0);           /* stored */
            zip_put16(&b, 0);           /* DOS time */
            zip_put16(&b, 0x0021u);     /* DOS date 1980-01-01 */
            zip_put32(&b, e->crc);
            zip_put32(&b, (uint32_t)e->len);
            zip_put32(&b, (uint32_t)e->len);
            zip_put16(&b, (unsigned)e->name_len);
            zip_put16(&b, 0);           /* extra length */
            ok = yamd_md_buf_append(&b, e->name, e->name_len);
        }
        if (ok && e->len) ok = yamd_md_buf_append(&b, (const char *)e->data, e->len);
        pos += (uint32_t)need;
    }
    cd_offset = b.len;
    for (i = 0; i < zip->count && ok; i++) {
        const zip_entry *e = &zip->entries[i];
        size_t need = 46 + e->name_len;
        if ((size_t)pos + need > 0xffffffffu) {
            ok = 0;
            break;
        }
        ok = yamd_md_buf_append(&b, "PK\x01\x02", 4);
        if (ok) {
            zip_put16(&b, 20);          /* version made by */
            zip_put16(&b, 20);          /* version needed */
            zip_put16(&b, 0x0800u);
            zip_put16(&b, 0);
            zip_put16(&b, 0);
            zip_put16(&b, 0x0021u);
            zip_put32(&b, e->crc);
            zip_put32(&b, (uint32_t)e->len);
            zip_put32(&b, (uint32_t)e->len);
            zip_put16(&b, (unsigned)e->name_len);
            zip_put16(&b, 0);           /* extra length */
            zip_put16(&b, 0);           /* comment length */
            zip_put16(&b, 0);           /* disk number */
            zip_put16(&b, 0);           /* internal attributes */
            zip_put32(&b, 0);           /* external attributes */
            zip_put32(&b, e->offset);
            ok = yamd_md_buf_append(&b, e->name, e->name_len);
        }
        pos += (uint32_t)need;
    }
    cd_size = b.len - cd_offset;
    if (ok && (size_t)pos + 22 > 0xffffffffu) ok = 0;
    if (ok) {
        ok = yamd_md_buf_append(&b, "PK\x05\x06", 4);
        if (ok) {
            zip_put16(&b, 0);
            zip_put16(&b, 0);
            zip_put16(&b, (unsigned)zip->count);
            zip_put16(&b, (unsigned)zip->count);
            zip_put32(&b, (uint32_t)cd_size);
            zip_put32(&b, (uint32_t)cd_offset);
            zip_put16(&b, 0);           /* comment length */
        }
    }
    if (!ok || !b.data) {
        yamd_md_buf_free(&b);
        return 0;
    }
    *out = (unsigned char *)b.data;
    *out_len = b.len;
    b.data = NULL;
    yamd_md_buf_free(&b);
    return 1;
}

void yamd_zip_free(yamd_zip *zip) {
    size_t i;
    if (!zip) return;
    for (i = 0; i < zip->count; i++) {
        free(zip->entries[i].name);
        free(zip->entries[i].data);
    }
    free(zip->entries);
    free(zip);
}
