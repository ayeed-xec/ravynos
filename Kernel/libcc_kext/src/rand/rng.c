/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The kernel-facing random interface: a single HMAC_DRBG/SHA-256 instance
 * behind `struct ccrng_state`, plus unbiased ranged draws. The entropy is
 * supplied by the caller (`ccrng_seed`/`ccrng_reseed`); this file only
 * expands it. No allocation, and `ccrng_get()` is NULL until seeding succeeds.
 */

#include <corecrypto/cc.h>
#include <corecrypto/ccdrbg.h>
#include <corecrypto/ccrand.h>
#include <corecrypto/ccsha.h>

static struct ccdrbg_info system_info;
static struct ccdrbg_state system_drbg;
static int system_seeded;

static int system_generate(struct ccrng_state *rng, size_t out_len, void *out)
{
    (void)rng;
    if (!system_seeded) {
        return -1;
    }
    return ccdrbg_generate(&system_info, &system_drbg, out_len, out, 0, NULL) == CCDRBG_STATUS_OK
               ? 0
               : -1;
}

static struct ccrng_state system_rng = {system_generate};

struct ccrng_state *ccrng_get(void)
{
    return system_seeded ? &system_rng : NULL;
}

int ccrng_seed(size_t entropy_len, const void *entropy, size_t nonce_len, const void *nonce,
               size_t personalization_len, const void *personalization)
{
    struct ccdrbg_info *info = &system_info;
    int status;

    ccdrbg_init_info(info, ccsha256_di());
    status = ccdrbg_init(info, &system_drbg, entropy_len, entropy, nonce_len, nonce,
                         personalization_len, personalization);
    if (status != CCDRBG_STATUS_OK) {
        ccdrbg_uninstantiate(&system_drbg);
        system_seeded = 0;
        return status;
    }
    system_seeded = 1;
    return 0;
}

int ccrng_reseed(size_t entropy_len, const void *entropy, size_t additional_len,
                 const void *additional)
{
    if (!system_seeded) {
        return CCDRBG_STATUS_ERR_PARAM;
    }
    return ccdrbg_reseed(&system_info, &system_drbg, entropy_len, entropy, additional_len,
                         additional);
}

uint64_t ccrng_uniform(struct ccrng_state *rng, uint64_t bound)
{
    unsigned char buf[8];
    uint64_t threshold;
    unsigned attempt;

    if (bound <= 1) {
        return 0;
    }

    /*
     * Lemire's multiply-and-reject method. For a full-width draw x the product
     * x * bound is taken in 128 bits; its high 64 bits are floor(x*bound/2^64),
     * an unbiased map onto [0, bound). The only correction is to reject the
     * `threshold` low fractions where the rounding would favour small outputs,
     * where threshold = 2^64 mod bound. `bound` is public, so the two-draw cap
     * leaks nothing and the probability of a second draw is at most 1/2.
     */
    threshold = (uint64_t)(0 - bound) % bound;

    for (attempt = 0; attempt < 2; attempt++) {
        uint64_t x = 0;
        __uint128_t product;
        uint64_t low;

        if (ccrng_generate(rng, sizeof(buf), buf) != 0) {
            cc_clear(sizeof(buf), buf);
            return 0;
        }
        for (size_t i = 0; i < sizeof(buf); i++) {
            x |= (uint64_t)buf[i] << ((unsigned)i * 8);
        }
        product = (__uint128_t)x * bound;
        low = (uint64_t)product;
        if (low >= threshold || attempt == 1) {
            uint64_t high = (uint64_t)(product >> 64);

            cc_clear(sizeof(buf), buf);
            return high;
        }
    }

    cc_clear(sizeof(buf), buf);
    return 0;
}
