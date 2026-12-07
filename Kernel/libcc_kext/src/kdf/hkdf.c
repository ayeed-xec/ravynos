/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * HKDF (RFC 5869) built on `cchmac`. The RFC's own Appendix A vectors are the
 * test cases: A.1 to A.3 are SHA-256 and A.4 to A.7 are SHA-1, the last of
 * which exercises the default salt of HashLen zero bytes.
 */

#include <corecrypto/cchkdf.h>
#include <corecrypto/cchmac.h>
#include <corecrypto/ccmem.h>
#include <corecrypto/ccsha.h>

int cchkdf_extract(const struct ccdigest_info *di, size_t salt_len, const void *salt,
                   size_t ikm_len, const void *ikm, unsigned char *prk)
{
    unsigned char zero_salt[CCK_MAX_STATE];

    if (salt_len == 0) {
        /* RFC 5869 §2.2: no salt is HashLen zero bytes, not an absent key. */
        memset(zero_salt, 0, di->output_size);
        cchmac(di, di->output_size, zero_salt, ikm_len, ikm, prk);
        cc_clear(sizeof(zero_salt), zero_salt);
    }
    else {
        cchmac(di, salt_len, salt, ikm_len, ikm, prk);
    }
    return 0;
}

int cchkdf_expand(const struct ccdigest_info *di, const unsigned char *prk, size_t info_len,
                  const void *info, size_t okm_len, unsigned char *okm)
{
    struct cchmac_ctx ctx;
    unsigned char t[CCK_MAX_STATE];
    size_t t_len = 0;
    size_t done = 0;
    unsigned n = 1;

    if (okm_len > cchkdf_max_okm(di)) {
        return -1;
    }

    while (done < okm_len) {
        unsigned char counter = (unsigned char)n;
        size_t take = okm_len - done;

        cchmac_init(di, &ctx, di->output_size, prk);
        if (t_len != 0) {
            cchmac_update(di, &ctx, t_len, t);
        }
        if (info_len != 0) {
            cchmac_update(di, &ctx, info_len, info);
        }
        cchmac_update(di, &ctx, 1, &counter);
        cchmac_final(di, &ctx, t);
        t_len = di->output_size;

        if (take > t_len) {
            take = t_len;
        }
        memcpy(okm + done, t, take);
        done += take;
        n++;
    }

    cc_clear(sizeof(t), t);
    return 0;
}

int cchkdf(const struct ccdigest_info *di, size_t salt_len, const void *salt, size_t ikm_len,
           const void *ikm, size_t info_len, const void *info, size_t okm_len, unsigned char *okm)
{
    unsigned char prk[CCK_MAX_STATE];
    int status;

    cchkdf_extract(di, salt_len, salt, ikm_len, ikm, prk);
    status = cchkdf_expand(di, prk, info_len, info, okm_len, okm);
    cc_clear(sizeof(prk), prk);
    return status;
}
