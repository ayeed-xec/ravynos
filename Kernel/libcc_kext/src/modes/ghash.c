/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * GHASH (SP 800-38D section 6.4). A 128-bit block is two big-endian 64-bit
 * words. Multiplication follows the spec's algorithm 1 bit for bit: X is read
 * most significant bit first, V starts as Y and is shifted right, and the
 * reduction polynomial's low term 0xe1 (R = 11100001 || 0^120) is applied
 * whenever the shifted-out bit was one. The branch is replaced with an
 * arithmetic mask so the running time does not depend on key material.
 */

#include "ghash.h"

static uint64_t load_be64(const unsigned char *p)
{
    return (uint64_t)p[0] << 56 | (uint64_t)p[1] << 48 | (uint64_t)p[2] << 40 |
           (uint64_t)p[3] << 32 | (uint64_t)p[4] << 24 | (uint64_t)p[5] << 16 |
           (uint64_t)p[6] << 8 | (uint64_t)p[7];
}

static void store_be64(unsigned char *p, uint64_t v)
{
    p[0] = (unsigned char)(v >> 56);
    p[1] = (unsigned char)(v >> 48);
    p[2] = (unsigned char)(v >> 40);
    p[3] = (unsigned char)(v >> 32);
    p[4] = (unsigned char)(v >> 24);
    p[5] = (unsigned char)(v >> 16);
    p[6] = (unsigned char)(v >> 8);
    p[7] = (unsigned char)v;
}

static void gf_mul(uint64_t z[2], const uint64_t x[2], const uint64_t y[2])
{
    uint64_t zh = 0;
    uint64_t zl = 0;
    uint64_t vh = y[0];
    uint64_t vl = y[1];

    for (unsigned int i = 0; i < 128; i++) {
        uint64_t xi = (i < 64) ? (x[0] >> (63 - i)) : (x[1] >> (127 - i));
        uint64_t m = (uint64_t)0 - (xi & 1u);
        uint64_t carry;

        zh ^= vh & m;
        zl ^= vl & m;

        carry = (uint64_t)0 - (vl & 1u);
        vl = (vl >> 1) | (vh << 63);
        vh = (vh >> 1) ^ (0xe100000000000000ULL & carry);
    }

    z[0] = zh;
    z[1] = zl;
}

void ccghash_init(uint64_t h[2], uint64_t y[2], const unsigned char hbytes[CCGHASH_BLOCK_SIZE])
{
    h[0] = load_be64(hbytes);
    h[1] = load_be64(hbytes + 8);
    ccghash_reset(y);
}

void ccghash_reset(uint64_t y[2])
{
    y[0] = 0;
    y[1] = 0;
}

void ccghash_block(const uint64_t h[2], uint64_t y[2],
                   const unsigned char block[CCGHASH_BLOCK_SIZE])
{
    uint64_t x[2];

    x[0] = y[0] ^ load_be64(block);
    x[1] = y[1] ^ load_be64(block + 8);
    gf_mul(y, x, h);
}

void ccghash_blocks(const uint64_t h[2], uint64_t y[2], size_t nblocks, const unsigned char *data)
{
    for (size_t i = 0; i < nblocks; i++) {
        ccghash_block(h, y, data + i * CCGHASH_BLOCK_SIZE);
    }
}

void ccghash_pad_block(const uint64_t h[2], uint64_t y[2], size_t len, const unsigned char *data)
{
    unsigned char block[CCGHASH_BLOCK_SIZE] = {0};

    for (size_t i = 0; i < len; i++) {
        block[i] = data[i];
    }
    ccghash_block(h, y, block);
}

void ccghash_output(const uint64_t y[2], unsigned char out[CCGHASH_BLOCK_SIZE])
{
    store_be64(out, y[0]);
    store_be64(out + 8, y[1]);
}
