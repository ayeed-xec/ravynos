/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * HMAC (RFC 2104) in the shape the kernel builds it (RFC 4231's own examples
 * are the vectors). `cchmac_init` hashes a key longer than one block first and
 * keeps the outer pad until `cchmac_final`, so `cchmac_update` may be called
 * any number of times in between.
 */

#include <corecrypto/cchmac.h>
#include <corecrypto/ccmem.h>
#include <corecrypto/ccsha.h>

void cchmac_init(const struct ccdigest_info *di, struct cchmac_ctx *ctx, size_t key_len,
                 const void *key)
{
    unsigned char k[CCK_MAX_BLOCK];
    unsigned char hashed[CCK_MAX_STATE];
    unsigned char ipad[CCK_MAX_BLOCK];

    memset(k, 0, sizeof(k));
    if (key_len > di->block_size) {
        ccdigest(di, key_len, key, hashed);
        memcpy(k, hashed, di->output_size);
        cc_clear(sizeof(hashed), hashed);
    }
    else if (key_len != 0) {
        memcpy(k, key, key_len);
    }

    for (size_t i = 0; i < di->block_size; i++) {
        ipad[i] = (unsigned char)(k[i] ^ 0x36);
        ctx->opad[i] = (unsigned char)(k[i] ^ 0x5c);
    }
    ccdigest_init(di, (ccdigest_ctx_t)ctx->inner);
    ccdigest_update(di, (ccdigest_ctx_t)ctx->inner, di->block_size, ipad);
    ccdigest_init(di, (ccdigest_ctx_t)ctx->outer);
    ccdigest_update(di, (ccdigest_ctx_t)ctx->outer, di->block_size, ctx->opad);
    cc_clear(sizeof(ipad), ipad);
    cc_clear(sizeof(k), k);
}

void cchmac_update(const struct ccdigest_info *di, struct cchmac_ctx *ctx, size_t data_len,
                   const void *data)
{
    ccdigest_update(di, (ccdigest_ctx_t)ctx->inner, data_len, data);
}

void cchmac_final(const struct ccdigest_info *di, struct cchmac_ctx *ctx, unsigned char *mac)
{
    unsigned char inner[CCK_MAX_STATE];

    ccdigest_final(di, (ccdigest_ctx_t)ctx->inner, inner);
    ccdigest_update(di, (ccdigest_ctx_t)ctx->outer, di->output_size, inner);
    ccdigest_final(di, (ccdigest_ctx_t)ctx->outer, mac);
    cc_clear(sizeof(inner), inner);
    cc_clear(sizeof(*ctx), ctx);
}

void cchmac(const struct ccdigest_info *di, size_t key_len, const void *key, size_t data_len,
            const void *data, unsigned char *mac)
{
    struct cchmac_ctx ctx;

    cchmac_init(di, &ctx, key_len, key);
    cchmac_update(di, &ctx, data_len, data);
    cchmac_final(di, &ctx, mac);
}
