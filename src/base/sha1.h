/*
 * SHA-1 message digest (FIPS 180-4).
 *
 * Used to fingerprint disk images and extracted files, the way ROM databases
 * identify dumps. It is not used for anything security related.
 */
#ifndef V2_BASE_SHA1_H
#define V2_BASE_SHA1_H

#include <stddef.h>
#include <stdint.h>

enum { V2_SHA1_DIGEST_SIZE = 20, V2_SHA1_HEX_SIZE = 41 /* 40 digits and a NUL */ };

typedef struct v2_sha1_ctx {
    uint32_t state[5];
    uint64_t length; /* bytes hashed so far */
    uint8_t block[64];
    size_t used; /* bytes waiting in block */
} v2_sha1_ctx;

void v2_sha1_init(v2_sha1_ctx *ctx);
void v2_sha1_update(v2_sha1_ctx *ctx, const void *data, size_t size);
void v2_sha1_final(v2_sha1_ctx *ctx, uint8_t digest[V2_SHA1_DIGEST_SIZE]);

/* One-shot helpers. */
void v2_sha1(const void *data, size_t size, uint8_t digest[V2_SHA1_DIGEST_SIZE]);
void v2_sha1_hex(const void *data, size_t size, char hex[V2_SHA1_HEX_SIZE]);
void v2_sha1_digest_to_hex(const uint8_t digest[V2_SHA1_DIGEST_SIZE], char hex[V2_SHA1_HEX_SIZE]);

#endif
