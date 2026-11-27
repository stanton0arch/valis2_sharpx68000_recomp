/*
 * SHA-1 message digest (FIPS 180-4, section 6.1).
 */
#include "base/sha1.h"

#include <string.h>

#include "base/bytes.h"

static uint32_t rotate_left(uint32_t value, unsigned count)
{
    return (value << count) | (value >> (32u - count));
}

static void process_block(uint32_t state[5], const uint8_t block[64])
{
    uint32_t w[80];
    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];

    for (unsigned i = 0; i < 16; ++i) {
        w[i] = v2_read_be32(block + 4 * i);
    }
    for (unsigned i = 16; i < 80; ++i) {
        w[i] = rotate_left(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    for (unsigned i = 0; i < 80; ++i) {
        uint32_t f;
        uint32_t k;
        uint32_t t;

        if (i < 20) {
            f = (b & c) | (~b & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        t = rotate_left(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotate_left(b, 30);
        b = a;
        a = t;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

void v2_sha1_init(v2_sha1_ctx *ctx)
{
    ctx->state[0] = 0x67452301u;
    ctx->state[1] = 0xEFCDAB89u;
    ctx->state[2] = 0x98BADCFEu;
    ctx->state[3] = 0x10325476u;
    ctx->state[4] = 0xC3D2E1F0u;
    ctx->length = 0;
    ctx->used = 0;
}

void v2_sha1_update(v2_sha1_ctx *ctx, const void *data, size_t size)
{
    const uint8_t *p = data;

    ctx->length += size;
    if (ctx->used > 0) {
        const size_t room = sizeof ctx->block - ctx->used;
        const size_t take = (size < room) ? size : room;

        memcpy(ctx->block + ctx->used, p, take);
        ctx->used += take;
        p += take;
        size -= take;
        if (ctx->used < sizeof ctx->block) {
            return;
        }
        process_block(ctx->state, ctx->block);
        ctx->used = 0;
    }
    while (size >= sizeof ctx->block) {
        process_block(ctx->state, p);
        p += sizeof ctx->block;
        size -= sizeof ctx->block;
    }
    memcpy(ctx->block, p, size);
    ctx->used = size;
}

void v2_sha1_final(v2_sha1_ctx *ctx, uint8_t digest[V2_SHA1_DIGEST_SIZE])
{
    const uint64_t bit_length = ctx->length * 8u;

    /* Padding: a 1 bit, zeros up to 56 bytes modulo 64, then the bit length. */
    ctx->block[ctx->used++] = 0x80;
    if (ctx->used > 56) {
        memset(ctx->block + ctx->used, 0, sizeof ctx->block - ctx->used);
        process_block(ctx->state, ctx->block);
        ctx->used = 0;
    }
    memset(ctx->block + ctx->used, 0, 56 - ctx->used);
    v2_write_be32(ctx->block + 56, (uint32_t)(bit_length >> 32));
    v2_write_be32(ctx->block + 60, (uint32_t)bit_length);
    process_block(ctx->state, ctx->block);

    for (unsigned i = 0; i < 5; ++i) {
        v2_write_be32(digest + 4 * i, ctx->state[i]);
    }
    memset(ctx, 0, sizeof *ctx);
}

void v2_sha1(const void *data, size_t size, uint8_t digest[V2_SHA1_DIGEST_SIZE])
{
    v2_sha1_ctx ctx;

    v2_sha1_init(&ctx);
    v2_sha1_update(&ctx, data, size);
    v2_sha1_final(&ctx, digest);
}

void v2_sha1_digest_to_hex(const uint8_t digest[V2_SHA1_DIGEST_SIZE], char hex[V2_SHA1_HEX_SIZE])
{
    static const char digits[] = "0123456789abcdef";

    for (unsigned i = 0; i < V2_SHA1_DIGEST_SIZE; ++i) {
        hex[2 * i] = digits[digest[i] >> 4];
        hex[2 * i + 1] = digits[digest[i] & 15u];
    }
    hex[2 * V2_SHA1_DIGEST_SIZE] = '\0';
}

void v2_sha1_hex(const void *data, size_t size, char hex[V2_SHA1_HEX_SIZE])
{
    uint8_t digest[V2_SHA1_DIGEST_SIZE];

    v2_sha1(data, size, digest);
    v2_sha1_digest_to_hex(digest, hex);
}
