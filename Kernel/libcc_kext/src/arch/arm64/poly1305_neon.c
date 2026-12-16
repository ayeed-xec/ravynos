/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include <corecrypto/ccmem.h>
#include <corecrypto/ccpoly1305.h>

#if defined(__aarch64__)

#include "poly1305_64_priv.h"

void ccpoly1305_update_neon(struct ccpoly1305_ctx *ctx, size_t nbytes, const void *data)
{
    const unsigned char *p = (const unsigned char *)data;
    struct cc_poly64 acc;

    if (ctx->used != 0 || nbytes < CCPOLY1305_BLOCK_SIZE) {
        size_t take = CCPOLY1305_BLOCK_SIZE - ctx->used;

        if (take > nbytes) {
            take = nbytes;
        }
        memcpy(ctx->buf + ctx->used, p, take);
        ctx->used += take;
        p += take;
        nbytes -= take;
        if (ctx->used != CCPOLY1305_BLOCK_SIZE) {
            return;
        }
        cc_poly64_enter(&acc, ctx);
        cc_poly64_block(&acc, ctx->buf);
        ctx->used = 0;
    }
    else {
        cc_poly64_enter(&acc, ctx);
    }

    while (nbytes >= CCPOLY1305_BLOCK_SIZE) {
        cc_poly64_block(&acc, p);
        p += CCPOLY1305_BLOCK_SIZE;
        nbytes -= CCPOLY1305_BLOCK_SIZE;
    }
    cc_poly64_leave(&acc, ctx);
    cc_clear(sizeof(acc), &acc);

    if (nbytes != 0) {
        memcpy(ctx->buf, p, nbytes);
        ctx->used = nbytes;
    }
}

#else /* !__aarch64__ */

typedef int cc_poly1305_neon_unused;

#endif /* __aarch64__ */
