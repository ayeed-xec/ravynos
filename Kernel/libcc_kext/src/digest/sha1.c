/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/* SHA-1 (FIPS 180-4): the compression function `ccsha1_di` runs. */

#include <corecrypto/ccmem.h>
#include <corecrypto/ccsha1.h>
#include <stdint.h>

#include "pad.h"

static uint32_t rol(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32 - n));
}

static void sha1_compress(ccdigest_state_t state, size_t nblocks, const void *data)
{
    uint32_t h[5];
    const unsigned char *p = (const unsigned char *)data;

    memcpy(h, state, sizeof(h));
    for (size_t block = 0; block < nblocks; block++, p += 64) {
        uint32_t w[80];
        uint32_t a, b, c, d, e, t;

        for (int i = 0; i < 16; i++) {
            w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 |
                   (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
        }
        for (int i = 16; i < 80; i++) {
            w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        a = h[0];
        b = h[1];
        c = h[2];
        d = h[3];
        e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;

            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5a827999u;
            }
            else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1u;
            }
            else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdcu;
            }
            else {
                f = b ^ c ^ d;
                k = 0xca62c1d6u;
            }
            t = rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = t;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    memcpy(state, h, sizeof(h));
}

/* FIPS 180-4 §5.3.1: the five words `state` starts from. */
static const uint32_t sha1_iv[5] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u,
                                    0xc3d2e1f0u};

static void sha1_final(const struct ccdigest_info *di, ccdigest_ctx_t ctx, unsigned char *out)
{
    const uint32_t *h;

    cck_digest_pad(di, ctx, 8, 0);
    h = (const uint32_t *)ccdigest_state(di, ctx);
    for (int i = 0; i < 5; i++) {
        out[4 * i] = (unsigned char)(h[i] >> 24);
        out[4 * i + 1] = (unsigned char)(h[i] >> 16);
        out[4 * i + 2] = (unsigned char)(h[i] >> 8);
        out[4 * i + 3] = (unsigned char)h[i];
    }
}

const struct ccdigest_info ccsha1_ltc_di = {
    .output_size = CCSHA1_OUTPUT_SIZE,
    .state_size = CCSHA1_STATE_SIZE,
    .block_size = CCSHA1_BLOCK_SIZE,
    .compress = sha1_compress,
    .final = sha1_final,
    .initial_state = sha1_iv,
};

const struct ccdigest_info *ccsha1_di(void)
{
    return &ccsha1_ltc_di;
}
