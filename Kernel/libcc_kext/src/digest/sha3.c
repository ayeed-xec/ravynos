/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * SHA3-224/256/384/512 (FIPS 202 section 6.1) and SHAKE128/256 (section 6.2)
 * over the sponge in keccak.c. Each description carries the rate and the
 * domain byte that `struct ccdigest_info` has no room for.
 */

#include <corecrypto/cc.h>
#include <corecrypto/ccmem.h>
#include <corecrypto/ccsha3.h>

static const struct ccsha3_info sha3_224_info = {
    .di = {.output_size = 28,
           .state_size = CCSHA3_STATE_BYTES,
           .block_size = 144,
           .compress = NULL,
           .init = NULL,
           .final = NULL,
           .initial_state = NULL,
           .le_length = 0,
           .name = "sha3-224"},
    .rate = 144,
    .domain = CCSHA3_DOMAIN_SHA3,
};

static const struct ccsha3_info sha3_256_info = {
    .di = {.output_size = 32,
           .state_size = CCSHA3_STATE_BYTES,
           .block_size = 136,
           .compress = NULL,
           .init = NULL,
           .final = NULL,
           .initial_state = NULL,
           .le_length = 0,
           .name = "sha3-256"},
    .rate = 136,
    .domain = CCSHA3_DOMAIN_SHA3,
};

static const struct ccsha3_info sha3_384_info = {
    .di = {.output_size = 48,
           .state_size = CCSHA3_STATE_BYTES,
           .block_size = 104,
           .compress = NULL,
           .init = NULL,
           .final = NULL,
           .initial_state = NULL,
           .le_length = 0,
           .name = "sha3-384"},
    .rate = 104,
    .domain = CCSHA3_DOMAIN_SHA3,
};

static const struct ccsha3_info sha3_512_info = {
    .di = {.output_size = 64,
           .state_size = CCSHA3_STATE_BYTES,
           .block_size = 72,
           .compress = NULL,
           .init = NULL,
           .final = NULL,
           .initial_state = NULL,
           .le_length = 0,
           .name = "sha3-512"},
    .rate = 72,
    .domain = CCSHA3_DOMAIN_SHA3,
};

const struct ccdigest_info *ccsha3_224_di(void)
{
    return &sha3_224_info.di;
}

const struct ccdigest_info *ccsha3_256_di(void)
{
    return &sha3_256_info.di;
}

const struct ccdigest_info *ccsha3_384_di(void)
{
    return &sha3_384_info.di;
}

const struct ccdigest_info *ccsha3_512_di(void)
{
    return &sha3_512_info.di;
}

/* `di` is the first member of its ccsha3_info, so this recovers the rest. */
static const struct ccsha3_info *info_of(const struct ccdigest_info *di)
{
    return (const struct ccsha3_info *)di;
}

void ccsha3_init(const struct ccdigest_info *di, struct ccsha3_ctx *ctx)
{
    const struct ccsha3_info *info = info_of(di);

    cckeccak_init(ctx, info->rate, info->domain);
}

void ccsha3_update(const struct ccdigest_info *di, struct ccsha3_ctx *ctx, size_t len,
                   const void *data)
{
    (void)di;
    cckeccak_absorb(ctx, len, data);
}

void ccsha3_final(const struct ccdigest_info *di, struct ccsha3_ctx *ctx, unsigned char *digest)
{
    cckeccak_pad(ctx);
    cckeccak_squeeze(ctx, di->output_size, digest);
    cc_clear(sizeof(*ctx), ctx);
}

void ccsha3_digest(const struct ccdigest_info *di, size_t len, const void *data,
                   unsigned char *digest)
{
    struct ccsha3_ctx ctx;

    ccsha3_init(di, &ctx);
    cckeccak_absorb(&ctx, len, data);
    ccsha3_final(di, &ctx, digest);
}

void ccshake128_init(struct ccsha3_ctx *ctx)
{
    cckeccak_init(ctx, 168, CCSHA3_DOMAIN_SHAKE);
}

void ccshake256_init(struct ccsha3_ctx *ctx)
{
    cckeccak_init(ctx, 136, CCSHA3_DOMAIN_SHAKE);
}

void ccshake_update(struct ccsha3_ctx *ctx, size_t len, const void *data)
{
    cckeccak_absorb(ctx, len, data);
}

void ccshake_final(struct ccsha3_ctx *ctx)
{
    cckeccak_pad(ctx);
}

void ccshake_squeeze(struct ccsha3_ctx *ctx, size_t outlen, unsigned char *out)
{
    cckeccak_squeeze(ctx, outlen, out);
}

/* One-shot XOF: absorbs `in`, then pours outlen bytes and clears the state. */
static void shake_one_shot(struct ccsha3_ctx *ctx, size_t outlen, unsigned char *out, size_t inlen,
                           const void *in)
{
    cckeccak_absorb(ctx, inlen, in);
    cckeccak_pad(ctx);
    cckeccak_squeeze(ctx, outlen, out);
    cc_clear(sizeof(*ctx), ctx);
}

void ccshake128(size_t outlen, unsigned char *out, size_t inlen, const void *in)
{
    struct ccsha3_ctx ctx;

    ccshake128_init(&ctx);
    shake_one_shot(&ctx, outlen, out, inlen, in);
}

void ccshake256(size_t outlen, unsigned char *out, size_t inlen, const void *in)
{
    struct ccsha3_ctx ctx;

    ccshake256_init(&ctx);
    shake_one_shot(&ctx, outlen, out, inlen, in);
}
