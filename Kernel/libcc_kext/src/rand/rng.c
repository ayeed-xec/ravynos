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

static struct ccdrbg_state system_drbg;
static int system_seeded;

static int system_generate(struct ccrng_state *rng, size_t out_len, void *out)
{
    (void)rng;
    if (!system_seeded) {
        return -1;
    }
    return ccdrbg_generate(&system_drbg, out_len, out, 0, NULL) == CCDRBG_STATUS_OK ? 0 : -1;
}

static struct ccrng_state system_rng = {system_generate};

struct ccrng_state *ccrng_get(void)
{
    return system_seeded ? &system_rng : NULL;
}

int ccrng_seed(size_t entropy_len, const void *entropy, size_t nonce_len, const void *nonce,
               size_t personalization_len, const void *personalization)
{
    struct ccdrbg_info info;
    int status;

    ccdrbg_init_info(&info, ccsha256_di());
    status = ccdrbg_init(&info, &system_drbg, entropy_len, entropy, nonce_len, nonce,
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
    return ccdrbg_reseed(&system_drbg, entropy_len, entropy, additional_len, additional);
}

uint64_t ccrng_uniform(struct ccrng_state *rng, uint64_t bound)
{
    unsigned char buf[8];
    uint64_t mask;
    uint64_t value;
    unsigned bits = 0;
    size_t nbytes;
    size_t i;

    if (bound <= 1) {
        return 0;
    }

    /* The smallest power-of-two width covering [0, bound). */
    for (uint64_t range = bound - 1; range != 0; range >>= 1) {
        bits++;
    }
    nbytes = ((size_t)bits + 7) / 8;
    mask = (bits >= 64) ? ~(uint64_t)0 : (((uint64_t)1 << bits) - 1);

    for (;;) {
        if (ccrng_generate(rng, nbytes, buf) != 0) {
            return 0;
        }
        value = 0;
        for (i = 0; i < nbytes; i++) {
            value |= (uint64_t)buf[i] << ((unsigned)i * 8);
        }
        value &= mask;
        if (value < bound) {
            cc_clear(sizeof(buf), buf);
            return value;
        }
    }
}
