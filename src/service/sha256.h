/* SHA-256 (FIPS 180-4). Used to verify a downloaded update against the
 * checksum GitHub reports for the release asset before it is run. */
#ifndef YAMD_SERVICE_SHA256_H
#define YAMD_SERVICE_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct yamd_sha256_ctx {
    uint32_t state[8];
    uint64_t total;      /* bytes hashed so far */
    unsigned char block[64];
    size_t used;         /* bytes in `block` */
} yamd_sha256_ctx;

void yamd_sha256_init(yamd_sha256_ctx *ctx);
void yamd_sha256_update(yamd_sha256_ctx *ctx, const void *data, size_t len);
/* Writes 64 lowercase hex digits plus a NUL terminator into `out_hex`. */
void yamd_sha256_final(yamd_sha256_ctx *ctx, char out_hex[65]);
/* One-shot convenience wrapper. */
void yamd_sha256_hex(const void *data, size_t len, char out_hex[65]);

#endif /* YAMD_SERVICE_SHA256_H */
