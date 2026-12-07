/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The buffering engine every digest in <corecrypto/ccsha.h> shares: it keeps a
 * partial block and a bit count, and hands whole blocks to `di->compress`.
 */

#include <corecrypto/ccdigest.h>
#include <corecrypto/ccmem.h>
#include <corecrypto/ccsha.h>

void ccdigest_init(const struct ccdigest_info *di, struct ccdigest_ctx *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    di->init(ctx->state);
}

/* The length field is 64 bits wide for SHA-1/256 and 128 for SHA-512; the
 * kernel's inputs never approach 2^64 bits, so one 64-bit count serves all. */
static void finish(const struct ccdigest_info *di, struct ccdigest_ctx *ctx, unsigned char *digest)
{
    static const unsigned char pad[CCK_MAX_BLOCK] = {0x80};
    size_t length = di->block_size == 128 ? 16 : 8;
    size_t used = ctx->index;
    size_t padlen = (used < di->block_size - length) ? di->block_size - length - used
                                                     : 2 * di->block_size - length - used;
    unsigned char bits[16] = {0};
    uint64_t nbits = ctx->nbits;

    for (size_t i = 0; i < 8; i++) {
        if (di->le_length) {
            bits[length - 8 + i] = (unsigned char)(nbits >> (8 * i));
        }
        else {
            bits[length - 1 - i] = (unsigned char)(nbits >> (8 * i));
        }
    }
    ccdigest_update(di, ctx, padlen, pad);
    ccdigest_update(di, ctx, length, bits);
    di->final(ctx->state, digest);
    cc_clear(sizeof(*ctx), ctx);
}

void ccdigest_update(const struct ccdigest_info *di, struct ccdigest_ctx *ctx, size_t len,
                     const void *data)
{
    const unsigned char *p = (const unsigned char *)data;

    ctx->nbits += (uint64_t)len * 8;
    if (ctx->index != 0) {
        size_t take = di->block_size - ctx->index;

        if (take > len) {
            take = len;
        }
        memcpy(ctx->buf + ctx->index, p, take);
        ctx->index += take;
        p += take;
        len -= take;
        if (ctx->index < di->block_size) {
            return;
        }
        di->compress(ctx->state, 1, ctx->buf);
        ctx->index = 0;
    }
    if (len >= di->block_size) {
        size_t blocks = len / di->block_size;

        di->compress(ctx->state, blocks, p);
        p += blocks * di->block_size;
        len -= blocks * di->block_size;
    }
    if (len != 0) {
        memcpy(ctx->buf, p, len);
        ctx->index = len;
    }
}

void ccdigest_final(const struct ccdigest_info *di, struct ccdigest_ctx *ctx, unsigned char *digest)
{
    finish(di, ctx, digest);
}

void ccdigest(const struct ccdigest_info *di, size_t len, const void *data, unsigned char *digest)
{
    struct ccdigest_ctx ctx;

    ccdigest_init(di, &ctx);
    ccdigest_update(di, &ctx, len, data);
    finish(di, &ctx, digest);
}
