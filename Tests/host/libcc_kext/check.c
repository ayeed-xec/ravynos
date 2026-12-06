/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The digest family of libcc_kext against published vectors: FIPS 180-4's
 * one-block and multi-block examples, so a wrong padding or bit count shows up
 * as a mismatch rather than as a plausible-looking hash.
 */

#include <corecrypto/cc.h>
#include <corecrypto/ccdigest.h>
#include <corecrypto/cchmac.h>
#include <corecrypto/ccsha.h>

#include <stdio.h>
#include <string.h>

static int failed;
static int passed;

static void hex(const unsigned char *in, size_t len, char *out)
{
    static const char digits[] = "0123456789abcdef";

    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 0xf];
    }
    out[2 * len] = 0;
}

static void expect(const char *what, const char *want, const unsigned char *got, size_t len)
{
    char text[2 * 64 + 1];

    hex(got, len, text);
    if (strcmp(text, want) == 0) {
        passed++;
    }
    else {
        fprintf(stderr, "  %s\n    want %s\n    got  %s\n", what, want, text);
        failed++;
    }
}

static void digest(const struct ccdigest_info *di, const char *text, const char *want)
{
    unsigned char out[64];

    ccdigest(di, strlen(text), text, out);
    expect(di->name, want, out, di->output_size);
}

/* The same input fed in awkward pieces must give the same digest. */
static void piecewise(const struct ccdigest_info *di, const char *text, const char *want)
{
    static const size_t sizes[] = {1, 3, 17, 64, 129};
    unsigned char out[64];

    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        struct ccdigest_ctx ctx;
        size_t len = strlen(text);

        ccdigest_init(di, &ctx);
        for (size_t at = 0; at < len; at += sizes[s]) {
            size_t take = len - at < sizes[s] ? len - at : sizes[s];

            ccdigest_update(di, &ctx, take, text + at);
        }
        ccdigest_final(di, &ctx, out);
        expect(di->name, want, out, di->output_size);
    }
}

int main(void)
{
    digest(ccsha1_di(), "abc", "a9993e364706816aba3e25717850c26c9cd0d89d");
    digest(ccsha1_di(), "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
           "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    digest(ccsha256_di(), "abc",
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    digest(ccsha256_di(), "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    digest(ccsha384_di(), "abc",
           "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed"
           "8086072ba1e7cc2358baeca134c825a7");
    digest(ccsha512_di(), "abc",
           "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
           "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    digest(ccsha512_di(),
           "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
           "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
           "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
           "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909");

    piecewise(ccsha1_di(), "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
              "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    piecewise(ccsha256_di(), "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    piecewise(ccsha512_di(), "abc",
              "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
              "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");

    /* RFC 4231's HMAC examples, including the two that hash a key longer
     * than the digest's block. */
    {
        unsigned char key[131];
        unsigned char mac[64];
        const char *text = "Hi There";
        static const unsigned char want1[32] = {
            0xb0, 0x34, 0x4c, 0x61, 0xd8, 0xdb, 0x38, 0x53, 0x5c, 0xa8, 0xaf,
            0xce, 0xaf, 0x0b, 0xf1, 0x2b, 0x88, 0x1d, 0xc2, 0x00, 0xc9, 0x83,
            0x3d, 0xa7, 0x26, 0xe9, 0x37, 0x6c, 0x2e, 0x32, 0xcf, 0xf7,
        };
        static const unsigned char want_long_key[32] = {
            0x9b, 0x09, 0xff, 0xa7, 0x1b, 0x94, 0x2f, 0xcb, 0x27, 0x63, 0x5f,
            0xbc, 0xd5, 0xb0, 0xe9, 0x44, 0xbf, 0xdc, 0x63, 0x64, 0x4f, 0x07,
            0x13, 0x93, 0x8a, 0x7f, 0x51, 0x53, 0x5c, 0x3a, 0x35, 0xe2,
        };
        static const char long_text[] =
            "This is a test using a larger than block-size key and a larger "
            "than block-size data. The key needs to be hashed before being "
            "used by the HMAC algorithm.";

        memset(key, 0x0b, 20);
        cchmac(ccsha256_di(), 20, key, strlen(text), text, mac);
        if (memcmp(mac, want1, sizeof(want1)) == 0) {
            passed++;
        }
        else {
            fprintf(stderr, "  hmac-sha256: RFC 4231 case 1\n");
            failed++;
        }

        memset(key, 0xaa, sizeof(key));
        cchmac(ccsha256_di(), sizeof(key), key, strlen(long_text), long_text, mac);
        if (memcmp(mac, want_long_key, sizeof(want_long_key)) == 0) {
            passed++;
        }
        else {
            fprintf(stderr, "  hmac-sha256: RFC 4231 case 6\n");
            failed++;
        }

        /* The streaming form must equal the one-shot form. */
        {
            struct cchmac_ctx ctx;

            memset(key, 0x4a, 20);
            cchmac_init(ccsha256_di(), &ctx, 20, key);
            for (size_t at = 0; at < strlen(long_text); at += 7) {
                size_t take = strlen(long_text) - at < 7 ? strlen(long_text) - at : 7;

                cchmac_update(ccsha256_di(), &ctx, take, long_text + at);
            }
            cchmac_final(ccsha256_di(), &ctx, mac);
            {
                unsigned char one_shot[64];

                cchmac(ccsha256_di(), 20, key, strlen(long_text), long_text, one_shot);
                if (memcmp(mac, one_shot, 32) == 0) {
                    passed++;
                }
                else {
                    fprintf(stderr, "  hmac: streamed differs from one-shot\n");
                    failed++;
                }
            }
        }
    }

    /* cc_cmp_safe: 0 when equal, 1 on any difference, including length-
     * identical buffers that differ in the last byte. */
    {
        const char a[] = "0123456789";
        const char b[] = "0123456789";
        const char c[] = "0123456788";

        if (cc_cmp_safe(sizeof(a) - 1, a, b) != 0) {
            fprintf(stderr, "  cc_cmp_safe: equal buffers\n");
            failed++;
        }
        else if (cc_cmp_safe(sizeof(a) - 1, a, c) != 1) {
            fprintf(stderr, "  cc_cmp_safe: differing buffers\n");
            failed++;
        }
        else {
            passed += 2;
        }
    }

    /* cc_clear zeroes exactly what it is given and nothing past it. */
    {
        unsigned char buf[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        static const unsigned char want[8] = {0, 0, 0, 0, 5, 6, 7, 8};

        cc_clear(4, buf);
        if (memcmp(buf, want, sizeof(want)) != 0) {
            fprintf(stderr, "  cc_clear: cleared too much or too little\n");
            failed++;
        }
        else {
            passed++;
        }
    }

    /* Pin the number of checks: a vector or a comparison dropped by accident
     * must fail here rather than quietly shrink the suite. */
    if (passed + failed != 28) {
        fprintf(stderr, "  ran %d checks, expected 28\n", passed + failed);
        failed++;
    }

    if (failed != 0) {
        printf("libcc_kext: %d passed, %d failed\n", passed, failed);
        return 1;
    }
    printf("libcc_kext: %d passed, 0 failed\n", passed);
    return 0;
}
