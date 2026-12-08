/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * Coverage-only driver: calls library entry points that no other host suite
 * reaches, so gcov measures them instead of reporting them as unexecuted.
 * Each call is checked against a known vector, so this cannot silently pass
 * on a broken implementation.
 */

#include <corecrypto/ccaes.h>
#include <corecrypto/ccchacha_compat.h>
#include <corecrypto/cck_der.h>
#include <corecrypto/ccmode_compat.h>
#include <corecrypto/ccrsa_pub.h>
#include <string.h>

static int failures;

static void expect_bytes(const void *got, const void *want, size_t n)
{
    if (memcmp(got, want, n) != 0) {
        failures++;
    }
}

/* SP 800-38A F.1.1: ECB-AES128, first block of the sample plaintext. */
static void check_aes_ecb(void)
{
    static const unsigned char key[16] = {
        0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
        0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c,
    };
    static const unsigned char pt[16] = {
        0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
        0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
    };
    static const unsigned char ct[16] = {
        0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60,
        0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97,
    };
    union {
        long long align;
        unsigned char raw[2048];
    } ctx;
    unsigned char out[16];
    const struct ccmode_ecb *enc = ccaes_ecb_encrypt_mode();
    const struct ccmode_ecb *dec = ccaes_ecb_decrypt_mode();

    if (enc == NULL || dec == NULL || enc->init == NULL || enc->crypt == NULL ||
        dec->init == NULL || dec->crypt == NULL) {
        failures++;
        return;
    }
    if (enc->init(enc, ctx.raw, 16, key) != 0) {
        failures++;
        return;
    }
    enc->crypt(enc, ctx.raw, 1, pt, out);
    expect_bytes(out, ct, sizeof ct);

    if (dec->init(dec, ctx.raw, 16, key) != 0) {
        failures++;
        return;
    }
    dec->crypt(dec, ctx.raw, 1, ct, out);
    expect_bytes(out, pt, sizeof pt);
}

/* FIPS 46-3 known answer: DES(0x133457799BBCDFF1) of 0x0123456789ABCDEF. */
static void check_des_ecb(void)
{
    static const unsigned char key[8] = {0x13, 0x34, 0x57, 0x79, 0x9b, 0xbc, 0xdf, 0xf1};
    static const unsigned char pt[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef};
    static const unsigned char ct[8] = {0x85, 0xe8, 0x13, 0x54, 0x0f, 0x0a, 0xb4, 0x05};
    union {
        long long align;
        unsigned char raw[2048];
    } ctx;
    unsigned char out[8];
    const struct ccmode_ecb *enc = ccdes_ecb_encrypt_mode();
    const struct ccmode_ecb *dec = ccdes_ecb_decrypt_mode();

    if (enc == NULL || dec == NULL || enc->init == NULL || enc->crypt == NULL ||
        dec->init == NULL || dec->crypt == NULL) {
        failures++;
        return;
    }
    if (enc->init(enc, ctx.raw, 8, key) != 0) {
        failures++;
        return;
    }
    enc->crypt(enc, ctx.raw, 1, pt, out);
    expect_bytes(out, ct, sizeof ct);

    if (dec->init(dec, ctx.raw, 8, key) != 0) {
        failures++;
        return;
    }
    dec->crypt(dec, ctx.raw, 1, ct, out);
    expect_bytes(out, pt, sizeof pt);
}

/* The RSA public-key parsers must reject malformed or oversized input. */
static void check_rsa_negative(void)
{
    union {
        long long align;
        unsigned char raw[16384];
    } ctx;
    struct ccrsa_pub_ctx *pubk = (struct ccrsa_pub_ctx *)ctx.raw;
    static const unsigned char garbage[] = {0x30, 0x82, 0xff, 0xff, 0x00};
    static const unsigned char zero_mod[4] = {0, 0, 0, 0};
    static const unsigned char mod[3] = {0xc5, 0x1f, 0x6d};
    static const unsigned char exp[3] = {0x01, 0x00, 0x01};
    static unsigned char big[CCRSA_MAX_MODULUS_BYTES + 1];

    if (ccrsa_make_pub(pubk, garbage, 0) == 0) {
        failures++;
    }
    if (ccrsa_make_pub(pubk, garbage, sizeof garbage) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(NULL, 3, exp, 3, mod) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, 3, NULL, 3, mod) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, 3, exp, 3, NULL) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, 0, exp, 3, mod) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, 3, exp, 0, mod) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, 3, exp, CCRSA_MAX_MODULUS_BYTES + 1, big) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, CCRSA_MAX_EXPONENT_BYTES + 1, big, 3, mod) == 0) {
        failures++;
    }
    if (ccrsa_make_pub_exp_mod(pubk, 3, exp, sizeof zero_mod, zero_mod) == 0) {
        failures++;
    }
}

/*
 * DER decoders must reject malformed input with -1 and leave the cursor
 * untouched; encoders return NULL when the element does not fit. These are
 * the error returns no vector suite reaches.
 */
static int der_rejected(const uint8_t *der, size_t len)
{
    const uint8_t *p = der;
    struct cck_der_tag tag;
    size_t n;
    uint8_t out[32];
    int neg;
    size_t out_len;

    p = der;
    if (cck_der_decode_tl(&tag, &n, &p, der + len) != 0) {
        return 1;
    }
    p = der;
    if (cck_der_decode_integer(&p, der + len, &neg, out, sizeof out, &out_len) == 0 &&
        p == der + len) {
        return 0;
    }
    return 1;
}

static void check_der_negative(void)
{
    /* Truncated tag / length forms. */
    static const uint8_t empty[] = {0x00};
    static const uint8_t long_tag[] = {0x1f, 0x81};
    static const uint8_t indefinite[] = {0x04, 0x80};
    static const uint8_t len_trunc[] = {0x04, 0x84, 0x00, 0x00};
    static const uint8_t len_overflow[] = {0x04, 0x05, 0x00};
    /* INTEGER: wrong tag, empty body, non-minimal positive and negative. */
    static const uint8_t int_wrong_tag[] = {0x04, 0x01, 0x00};
    static const uint8_t int_empty[] = {0x02, 0x00};
    static const uint8_t int_pad[] = {0x02, 0x02, 0x00, 0x01};
    static const uint8_t int_pad_neg[] = {0x02, 0x02, 0xff, 0x80};
    static const uint8_t int_trunc[] = {0x02, 0x03, 0x01};
    /* NULL and SEQUENCE with the wrong tag or a nonzero length. */
    static const uint8_t null_len[] = {0x05, 0x01, 0x00};
    static const uint8_t seq_primitive[] = {0x10, 0x00};
    /* BIT STRING with an unused count above 7. */
    static const uint8_t bits_unused[] = {0x03, 0x02, 0x08, 0x00};
    /* OID with a truncated arc and an empty body. */
    static const uint8_t oid_trunc[] = {0x06, 0x02, 0x2a};
    static const uint8_t oid_empty[] = {0x06, 0x00};

    const uint8_t *p;
    struct cck_der_tag tag;
    size_t n = 0;
    uint8_t out[8];
    size_t out_len;
    int neg;
    const uint8_t *content;
    const uint8_t *content_end;
    unsigned unused;
    char dotted[64];
    size_t dotted_len;
    uint8_t buf[8];

    /* Each malformed element must be rejected. */
    if (!der_rejected(empty, 0) || !der_rejected(long_tag, sizeof long_tag) ||
        !der_rejected(indefinite, sizeof indefinite) ||
        !der_rejected(len_trunc, sizeof len_trunc) ||
        !der_rejected(len_overflow, sizeof len_overflow) ||
        !der_rejected(int_wrong_tag, sizeof int_wrong_tag) ||
        !der_rejected(int_empty, sizeof int_empty) || !der_rejected(int_pad, sizeof int_pad) ||
        !der_rejected(int_pad_neg, sizeof int_pad_neg) ||
        !der_rejected(int_trunc, sizeof int_trunc)) {
        failures++;
    }

    p = int_pad;
    if (cck_der_decode_integer(&p, int_pad + sizeof int_pad, &neg, out, 0, &out_len) == 0) {
        failures++;
    }
    p = (const uint8_t *)"\x02\x01\x05";
    if (cck_der_decode_integer(&p, p + 3, &neg, NULL, sizeof out, &out_len) == 0) {
        failures++;
    }
    p = (const uint8_t *)"\x02\x01\x85";
    if (cck_der_decode_integer(&p, p + 3, &neg, out, 0, &out_len) == 0) {
        failures++;
    }
    p = (const uint8_t *)"\x02\x01\x85";
    if (cck_der_decode_integer(&p, p + 3, &neg, NULL, sizeof out, &out_len) == 0) {
        failures++;
    }

    p = null_len;
    if (cck_der_decode_null(&p, null_len + sizeof null_len) == 0) {
        failures++;
    }
    p = seq_primitive;
    if (cck_der_decode_sequence(&p, seq_primitive + sizeof seq_primitive, &content, &content_end) ==
        0) {
        failures++;
    }
    p = bits_unused;
    if (cck_der_decode_bit_string(&p, bits_unused + sizeof bits_unused, out, sizeof out, &out_len,
                                  &unused) == 0) {
        failures++;
    }
    p = oid_trunc;
    if (cck_der_decode_oid(&p, oid_trunc + sizeof oid_trunc, dotted, sizeof dotted, &dotted_len) ==
        0) {
        failures++;
    }
    p = oid_empty;
    if (cck_der_decode_oid(&p, oid_empty + sizeof oid_empty, dotted, sizeof dotted, &dotted_len) ==
        0) {
        failures++;
    }

    /* Encoders must report overflow rather than write past the buffer. */
    tag.cls = CCK_DER_CLASS_UNIVERSAL;
    tag.constructed = 0;
    tag.number = CCK_DER_TAG_INTEGER;
    if (cck_der_encode_tag(tag, buf, buf + 0) != NULL) {
        failures++;
    }
    if (cck_der_encode_len(128, buf, buf + 1) != NULL) {
        failures++;
    }
    if (cck_der_encode_tl(tag, 5, buf, buf + 1) != NULL) {
        failures++;
    }
    if (cck_der_encode_null(buf, buf) != NULL) {
        failures++;
    }
    if (cck_der_encode_oid("1.2.840.113549", buf, buf + 1) != NULL) {
        failures++;
    }
    if (cck_der_encode_octet_string((const uint8_t *)"\x01\x02", 2, buf, buf + 1) != NULL) {
        failures++;
    }
    if (cck_der_encode_bit_string((const uint8_t *)"\x01", 1, 8, buf, buf + 8) != NULL) {
        failures++;
    }
    if (cck_der_encode_integer(0, (const uint8_t *)"\x01", 1, buf, buf) != NULL) {
        failures++;
    }
    if (cck_der_encode_body((const uint8_t *)"\x01", 1, buf, buf) != NULL) {
        failures++;
    }
    if (cck_der_encode_constructed(tag, buf, buf, buf) != NULL) {
        failures++;
    }
    (void)n;
}

/* incnonce adds one to the 96-bit little-endian nonce, with carry. */
static void check_chacha_incnonce(void)
{
    const struct ccchacha20poly1305_fns *fns = &ccchacha20poly1305_fns;
    struct ccchacha20poly1305_ctx ctx;
    unsigned char nonce[12] = {0xff, 0xff, 0xff, 0xff, 0x01, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x40};
    static const unsigned char want[12] = {0x00, 0x00, 0x00, 0x00, 0x02, 0x00,
                                           0x00, 0x00, 0x00, 0x00, 0x00, 0x40};
    static const unsigned char key[32] = {0};

    if (fns->init == NULL || fns->incnonce == NULL || fns->info == NULL) {
        failures++;
        return;
    }
    if (fns->init(fns->info(), &ctx, key) != 0) {
        failures++;
        return;
    }
    if (fns->incnonce(fns->info(), &ctx, nonce) != 0) {
        failures++;
        return;
    }
    expect_bytes(nonce, want, sizeof want);
}

int main(void)
{
    check_aes_ecb();
    check_des_ecb();
    check_der_negative();
    check_rsa_negative();
    check_chacha_incnonce();
    return failures != 0;
}
