#include "core/zip.h"

#include "core/inflate.h"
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


/* ---- ZIP reader --------------------------------------------------------- */

typedef struct zip_r_entry {
    char *name;
    size_t name_len;
    uint32_t flags;
    uint32_t method;
    uint32_t crc;
    uint32_t csize;
    uint32_t usize;
    uint32_t local_off;
} zip_r_entry;

struct yamd_zip_reader {
    const unsigned char *data;
    size_t len;
    zip_r_entry *entries;
    int count;
};

static unsigned zip_get16(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static uint32_t zip_get32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

yamd_zip_reader *yamd_zip_reader_open(const unsigned char *data, size_t len) {
    yamd_zip_reader *r;
    size_t eocd = (size_t)-1, scan, cd_off, cd_size, pos;
    unsigned total, i;
    if (!data || len < 22) return NULL;
    for (scan = len - 22 + 1; scan-- > 0;) {
        if (data[scan] == 0x50 && data[scan + 1] == 0x4b && data[scan + 2] == 0x05 &&
            data[scan + 3] == 0x06) {
            eocd = scan;
            break;
        }
    }
    if (eocd == (size_t)-1) return NULL;
    if (zip_get16(data + eocd + 4) != 0 || zip_get16(data + eocd + 6) != 0) return NULL;
    total = zip_get16(data + eocd + 8);
    if (total != zip_get16(data + eocd + 10)) return NULL;
    cd_size = zip_get32(data + eocd + 12);
    cd_off = zip_get32(data + eocd + 16);
    if (zip_get16(data + eocd + 20) != len - eocd - 22) return NULL;
    if (total == 0xffffu || cd_size == 0xffffffffu || cd_off == 0xffffffffu) return NULL;
    if (cd_off > len || cd_size > len - cd_off || cd_off + cd_size > eocd) return NULL;
    r = (yamd_zip_reader *)calloc(1, sizeof *r);
    if (!r) return NULL;
    r->data = data;
    r->len = len;
    if (total) {
        r->entries = (zip_r_entry *)calloc(total, sizeof *r->entries);
        if (!r->entries) {
            free(r);
            return NULL;
        }
    }
    pos = cd_off;
    for (i = 0; i < total; i++) {
        zip_r_entry *e = &r->entries[i];
        size_t name_len, extra_len, comment_len;
        if (pos + 46 > cd_off + cd_size) goto fail;
        if (data[pos] != 0x50 || data[pos + 1] != 0x4b || data[pos + 2] != 0x01 ||
            data[pos + 3] != 0x02)
            goto fail;
        e->flags = zip_get16(data + pos + 8);
        e->method = zip_get16(data + pos + 10);
        e->crc = zip_get32(data + pos + 16);
        e->csize = zip_get32(data + pos + 20);
        e->usize = zip_get32(data + pos + 24);
        name_len = zip_get16(data + pos + 28);
        extra_len = zip_get16(data + pos + 30);
        comment_len = zip_get16(data + pos + 32);
        e->local_off = zip_get32(data + pos + 42);
        if ((e->flags & 1u) != 0 || (e->method != 0 && e->method != 8)) goto fail;
        if (e->csize == 0xffffffffu || e->usize == 0xffffffffu ||
            e->local_off == 0xffffffffu || name_len == 0)
            goto fail;
        if (pos + 46 + name_len + extra_len + comment_len > cd_off + cd_size) goto fail;
        e->name = (char *)malloc(name_len + 1);
        if (!e->name) goto fail;
        memcpy(e->name, data + pos + 46, name_len);
        e->name[name_len] = '\0';
        e->name_len = name_len;
        pos += 46 + name_len + extra_len + comment_len;
    }
    if (pos != cd_off + cd_size) goto fail;
    r->count = (int)total;
    return r;

fail:
    yamd_zip_reader_close(r);
    return NULL;
}

void yamd_zip_reader_close(yamd_zip_reader *reader) {
    int i;
    if (!reader) return;
    for (i = 0; i < reader->count; i++) free(reader->entries[i].name);
    free(reader->entries);
    free(reader);
}

int yamd_zip_reader_count(const yamd_zip_reader *reader) {
    return reader ? reader->count : 0;
}

const char *yamd_zip_reader_name(const yamd_zip_reader *reader, int index) {
    if (!reader || index < 0 || index >= reader->count) return NULL;
    return reader->entries[index].name;
}

int yamd_zip_reader_extract(const yamd_zip_reader *reader, int index, unsigned char **out,
                            size_t *out_len) {
    const zip_r_entry *e;
    const unsigned char *local, *payload;
    size_t name_len, extra_len, data_off;
    unsigned char *raw = NULL;
    int ok = 0;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!reader || !out || !out_len || index < 0 || index >= reader->count) return 0;
    e = &reader->entries[index];
    if ((size_t)e->local_off > reader->len || reader->len - e->local_off < 30) return 0;
    local = reader->data + e->local_off;
    if (local[0] != 0x50 || local[1] != 0x4b || local[2] != 0x03 || local[3] != 0x04) return 0;
    if (zip_get16(local + 6) != (unsigned)e->flags ||
        zip_get16(local + 8) != (unsigned)e->method || zip_get32(local + 14) != e->crc)
        return 0;
    name_len = zip_get16(local + 26);
    extra_len = zip_get16(local + 28);
    if (name_len != e->name_len || local + 30 > reader->data + reader->len) return 0;
    if (reader->len - e->local_off < 30 + name_len + extra_len) return 0;
    if (memcmp(local + 30, e->name, e->name_len) != 0) return 0;
    data_off = (size_t)e->local_off + 30 + name_len + extra_len;
    payload = reader->data + data_off;
    if (data_off > reader->len || e->csize > reader->len - data_off) return 0;
    if (e->method == 0) {
        if (e->csize != e->usize) return 0;
        raw = (unsigned char *)malloc((size_t)e->usize + 1);
        if (!raw) return 0;
        if (e->usize) memcpy(raw, payload, e->usize);
        raw[e->usize] = '\0';
    } else {
        size_t raw_len = 0;
        if (!yamd_inflate_raw(payload, e->csize, &raw, &raw_len)) return 0;
        if (raw_len != e->usize) {
            free(raw);
            return 0;
        }
    }
    if (zip_crc32(raw, e->usize) != e->crc) {
        free(raw);
        return 0;
    }
    *out = raw;
    *out_len = e->usize;
    ok = 1;
    return ok;
}

int yamd_zip_reader_read(const yamd_zip_reader *reader, const char *name, unsigned char **out,
                         size_t *out_len) {
    int i;
    if (!reader || !name) return 0;
    for (i = 0; i < reader->count; i++) {
        if (strcmp(reader->entries[i].name, name) == 0)
            return yamd_zip_reader_extract(reader, i, out, out_len);
    }
    return 0;
}
