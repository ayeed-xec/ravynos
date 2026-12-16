/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include <corecrypto/ccmlkem.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

int ccmlkem_arith_matches(void);

static int mlkem_cases(void)
{
    static const enum ccmlkem_param sets[3] = {CCMLKEM_512, CCMLKEM_768, CCMLKEM_1024};
    static uint8_t pk[1568], sk[3168], ct[1568];
    uint8_t d[32], z[32], m[32], ss[32], back[32];
    int bad = 0;

    for (unsigned round = 0; round < 48; round++) {
        const enum ccmlkem_param set = sets[round % 3];

        for (unsigned i = 0; i < 32; i++) {
            d[i] = (uint8_t)(round * 7u + i);
            z[i] = (uint8_t)(round * 11u + 3u * i + 1u);
            m[i] = (uint8_t)(round < 3 ? 0xffu : round * 13u + 5u * i + 2u);
        }
        if (ccmlkem_keygen(set, d, z, pk, sk) != 0 || ccmlkem_encaps(set, pk, m, ct, ss) != 0 ||
            ccmlkem_decaps(set, sk, ct, back) != 0 || memcmp(ss, back, 32) != 0) {
            fprintf(stderr, "ml-kem: round %u does not round-trip\n", round);
            bad = 1;
        }
        fwrite(pk, 1, ccmlkem_pk_nbytes(set), stdout);
        fwrite(sk, 1, ccmlkem_sk_nbytes(set), stdout);
        fwrite(ct, 1, ccmlkem_ct_nbytes(set), stdout);
        fwrite(ss, 1, 32, stdout);

        ct[round % ccmlkem_ct_nbytes(set)] ^= (uint8_t)(1u << (round % 8));
        if (ccmlkem_decaps(set, sk, ct, back) != 0 || memcmp(ss, back, 32) == 0) {
            fprintf(stderr, "ml-kem: round %u accepts a changed ciphertext\n", round);
            bad = 1;
        }
        fwrite(back, 1, 32, stdout);
    }
    return bad;
}

int main(void)
{
    int bad = 0;

    if (ccmlkem_arith_matches() != 1) {
        fprintf(stderr,
                "ml-kem: the reductions, tables or transforms differ from plain arithmetic\n");
        bad = 1;
    }
    bad |= mlkem_cases();
    return bad;
}
