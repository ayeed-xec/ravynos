/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * ChaCha20, written from RFC 8439 section 2.3: twenty rounds of quarter
 * rounds over the 16-word state, the state added back in, and the result
 * serialised little-endian. `ccchacha20_crypt` keeps the unused tail of a
 * keystream block in the context so a caller may split the message anywhere.
 *
 * The counter is 32 bits, as the RFC's IETF variant defines it; a call that
 * would cross block 2^32 is refused with -1 rather than wrapped.
 */

#include <corecrypto/cchacha.h>
#include <corecrypto/ccmem.h>

#define QR(a, b, c, d)                                                                             \
    do {                                                                                           \
        a += b;                                                                                    \
        d ^= a;                                                                                    \
        d = (d << 16) | (d >> 16);                                                                 \
        c += d;                                                                                    \
        b ^= c;                                                                                    \
        b = (b << 12) | (b >> 20);                                                                 \
        a += b;                                                                                    \
        d ^= a;                                                                                    \
        d = (d << 8) | (d >> 24);                                                                  \
        c += d;                                                                                    \
        b ^= c;                                                                                    \
        b = (b << 7) | (b >> 25);                                                                  \
    } while (0)

static uint32_t load32(const void *p)
{
    const unsigned char *b = (const unsigned char *)p;

    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void store32(void *p, uint32_t v)
{
    unsigned char *b = (unsigned char *)p;

    b[0] = (unsigned char)v;
    b[1] = (unsigned char)(v >> 8);
    b[2] = (unsigned char)(v >> 16);
    b[3] = (unsigned char)(v >> 24);
}

void ccchacha20_block(const uint32_t state[CCCHACHA20_STATE_WORDS], void *out)
{
    uint32_t x[CCCHACHA20_STATE_WORDS];

    memcpy(x, state, sizeof(x));
    for (unsigned i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]);
        QR(x[1], x[5], x[9], x[13]);
        QR(x[2], x[6], x[10], x[14]);
        QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]);
        QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8], x[13]);
        QR(x[3], x[4], x[9], x[14]);
    }
    for (unsigned i = 0; i < CCCHACHA20_STATE_WORDS; i++) {
        store32((unsigned char *)out + 4 * i, x[i] + state[i]);
    }
    cc_clear(sizeof(x), x);
}

void ccchacha20_setup_state(uint32_t state[CCCHACHA20_STATE_WORDS], const void *key,
                            uint32_t counter, const void *nonce)
{
    static const char sigma[] = "expand 32-byte k";
    const unsigned char *k = (const unsigned char *)key;
    const unsigned char *n = (const unsigned char *)nonce;

    for (unsigned i = 0; i < 4; i++) {
        state[i] = load32(sigma + 4 * i);
    }
    for (unsigned i = 0; i < 8; i++) {
        state[4 + i] = load32(k + 4 * i);
    }
    state[12] = counter;
    state[13] = (n == NULL) ? 0 : load32(n);
    state[14] = (n == NULL) ? 0 : load32(n + 4);
    state[15] = (n == NULL) ? 0 : load32(n + 8);
}

int ccchacha20_init(struct ccchacha20_ctx *ctx, size_t key_len, const void *key)
{
    if (ctx == NULL || key == NULL || key_len != CCCHACHA20_KEY_SIZE) {
        return -1;
    }
    memset(ctx, 0, sizeof(*ctx));
    ccchacha20_setup_state(ctx->state, key, 0, NULL);
    ctx->flags = CCCHACHA20_KEY_SET;
    return 0;
}

int ccchacha20_set_nonce(struct ccchacha20_ctx *ctx, const void *nonce)
{
    if (ctx == NULL || nonce == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    ctx->state[13] = load32((const unsigned char *)nonce);
    ctx->state[14] = load32((const unsigned char *)nonce + 4);
    ctx->state[15] = load32((const unsigned char *)nonce + 8);
    ctx->blocks = 0;
    ctx->used = CCCHACHA20_BLOCK_SIZE;
    return 0;
}

int ccchacha20_set_counter(struct ccchacha20_ctx *ctx, uint32_t counter)
{
    if (ctx == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    ctx->state[12] = counter;
    ctx->blocks = 0;
    ctx->used = CCCHACHA20_BLOCK_SIZE;
    return 0;
}

int ccchacha20_crypt(struct ccchacha20_ctx *ctx, size_t nbytes, const void *in, void *out)
{
    const unsigned char *src = (const unsigned char *)in;
    unsigned char *dst = (unsigned char *)out;
    size_t left = nbytes;

    if (ctx == NULL || (ctx->flags & CCCHACHA20_KEY_SET) == 0) {
        return -1;
    }
    if (nbytes != 0 && (in == NULL || out == NULL)) {
        return -1;
    }

    while (left > 0) {
        size_t take;

        if (ctx->used == CCCHACHA20_BLOCK_SIZE) {
            uint32_t start = ctx->state[12] - ctx->blocks;

            /* The counter word must not wrap: refuse block 2^32 and beyond. */
            if ((uint64_t)start + (uint64_t)ctx->blocks > 0xffffffffULL) {
                return -1;
            }
            ccchacha20_block(ctx->state, ctx->keystream);
            ctx->state[12] = ctx->state[12] + 1;
            ctx->blocks++;
            ctx->used = 0;
        }
        take = CCCHACHA20_BLOCK_SIZE - ctx->used;
        if (take > left) {
            take = left;
        }
        for (size_t i = 0; i < take; i++) {
            dst[i] = (unsigned char)(src[i] ^ ctx->keystream[ctx->used + i]);
        }
        ctx->used += take;
        src += take;
        dst += take;
        left -= take;
    }
    return 0;
}
