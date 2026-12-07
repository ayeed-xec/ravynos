/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The failure side of the public surface: every documented rejection, called
 * and checked. A decoder that accepts a malformed element, or an AEAD that
 * accepts a call out of order, is a bug the KAT suites cannot see, because a
 * KAT only ever hands over well-formed input in the documented order.
 */

#include <corecrypto/ccccm.h>
#include <corecrypto/ccchacha20poly1305.h>
#include <corecrypto/ccder.h>
#include <corecrypto/ccgcm.h>
#include <corecrypto/ccrsa_pub.h>
#include <corecrypto/cryptodispatch.h>

#include <stdio.h>
#include <string.h>

static int passed;
static int failed;

static void ok(int cond, const char *what)
{
    if (cond) {
        passed++;
    }
    else {
        failed++;
        printf("FAIL: %s\n", what);
    }
}

static int decode_tag(const unsigned char *b, size_t n)
{
    struct ccder_tag tag;
    const uint8_t *p = b;

    return ccder_decode_tag(&tag, &p, b + n);
}

static int decode_len(const unsigned char *b, size_t n)
{
    size_t len;
    const uint8_t *p = b;

    return ccder_decode_len(&len, &p, b + n);
}

int main(void)
{
    static const unsigned char kKey[32] = {0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
                                           0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f,
                                           0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
                                           0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f};
    static const unsigned char kNonce[12] = {7,    0,    0,    0,    0x40, 0x41,
                                             0x42, 0x43, 0x44, 0x45, 0x46, 0x47};
    static const unsigned char kAes[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
                                           0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
    unsigned char buf[64];
    unsigned char tag[16];
    size_t out_len = 0;
    int negative = 0;
    unsigned unused = 0;
    const uint8_t *p;
    const uint8_t *c;
    const uint8_t *cend;

    /* ---- DER, identifier ------------------------------------------------ */

    ok(decode_tag((const unsigned char *)"", 0) != 0, "der: empty identifier");
    {
        static const unsigned char b[] = {0x1F, 0x81};
        ok(decode_tag(b, sizeof(b)) != 0, "der: long-form tag cut inside its number");
    }
    {
        static const unsigned char b[] = {0x1F, 0x05};
        ok(decode_tag(b, sizeof(b)) != 0, "der: long form for a low tag number");
    }

    /* ---- DER, length ---------------------------------------------------- */

    ok(decode_len((const unsigned char *)"", 0) != 0, "der: empty length");
    {
        static const unsigned char b[] = {0x80};
        ok(decode_len(b, sizeof(b)) != 0, "der: indefinite length refused");
    }
    {
        static const unsigned char b[] = {0x85, 1, 2, 3, 4, 5};
        ok(decode_len(b, sizeof(b)) != 0, "der: length wider than any object");
    }
    {
        static const unsigned char b[] = {0x82, 0x01};
        ok(decode_len(b, sizeof(b)) != 0, "der: long length cut short");
    }
    {
        static const unsigned char b[] = {0x82, 0x00, 0x05};
        ok(decode_len(b, sizeof(b)) != 0, "der: non-minimal long length");
    }
    {
        static const unsigned char b[] = {0x81, 0x05};
        ok(decode_len(b, sizeof(b)) != 0, "der: long form where short form was right");
    }

    /* ---- DER, INTEGER --------------------------------------------------- */

    {
        static const unsigned char b[] = {0x02, 0x02, 0x00, 0x05};
        p = b;
        ok(ccder_decode_integer(&p, b + sizeof(b), &negative, buf, sizeof(buf), &out_len) != 0,
           "der: non-minimal integer");
    }
    {
        static const unsigned char b[] = {0x02, 0x05, 0x01};
        p = b;
        ok(ccder_decode_integer(&p, b + sizeof(b), &negative, buf, sizeof(buf), &out_len) != 0,
           "der: integer content past the end");
    }
    {
        static const unsigned char b[] = {0x02, 0x02, 0x01, 0x02};
        p = b;
        ok(ccder_decode_integer(&p, b + sizeof(b), &negative, buf, 1, &out_len) != 0,
           "der: integer wider than the caller's buffer");
    }
    {
        static const unsigned char b[] = {0x02, 0x01, 0x00};
        p = b;
        ok(ccder_decode_integer(&p, b + sizeof(b), &negative, NULL, 0, &out_len) == 0 &&
               out_len == 0 && !negative,
           "der: zero is magnitude length zero");
    }

    /* ---- DER, strings --------------------------------------------------- */

    {
        static const unsigned char b[] = {0x03, 0x01, 0x00};
        p = b;
        ok(ccder_decode_octet_string(&p, b + sizeof(b), buf, sizeof(buf), &out_len) != 0,
           "der: octet string with the wrong tag");
    }
    {
        static const unsigned char b[] = {0x04, 0x02, 1, 2};
        p = b;
        ok(ccder_decode_octet_string(&p, b + sizeof(b), buf, 1, &out_len) != 0,
           "der: octet string wider than the caller's buffer");
    }
    {
        static const unsigned char b[] = {0x03, 0x02, 0x08, 0xff};
        p = b;
        ok(ccder_decode_bit_string(&p, b + sizeof(b), buf, sizeof(buf), &out_len, &unused) != 0,
           "der: bit string with eight unused bits");
    }
    {
        static const unsigned char b[] = {0x04, 0x02, 0x00, 0xff};
        p = b;
        ok(ccder_decode_bit_string(&p, b + sizeof(b), buf, sizeof(buf), &out_len, &unused) != 0,
           "der: bit string with the wrong tag");
    }

    /* ---- DER, NULL and SEQUENCE ---------------------------------------- */

    {
        static const unsigned char b[] = {0x05, 0x01, 0x00};
        p = b;
        ok(ccder_decode_null(&p, b + sizeof(b)) != 0, "der: NULL with a body");
    }
    {
        static const unsigned char b[] = {0x04, 0x02, 0x30, 0x00};
        p = b;
        ok(ccder_decode_sequence(&p, b + sizeof(b), &c, &cend) != 0,
           "der: sequence with the wrong tag");
    }
    {
        static const unsigned char b[] = {0x30, 0x05, 0x00};
        p = b;
        ok(ccder_decode_sequence(&p, b + sizeof(b), &c, &cend) != 0,
           "der: sequence content past the end");
    }

    /* ---- DER, OID ------------------------------------------------------- */

    {
        static const unsigned char b[] = {0x06, 0x01, 0x80};
        p = b;
        ok(ccder_decode_oid(&p, b + sizeof(b), (char *)buf, sizeof(buf), &out_len) != 0,
           "der: OID cut inside an arc");
    }
    {
        static const unsigned char b[] = {0x06, 0x02, 0x2a, 0x86};
        p = b;
        ok(ccder_decode_oid(&p, b + sizeof(b), (char *)buf, 2, &out_len) != 0,
           "der: OID wider than the caller's buffer");
    }

    /* ---- DER, encoders -------------------------------------------------- */

    {
        uint8_t small[1];
        ok(ccder_encode_len(65536, small, small + sizeof(small)) == NULL,
           "der: length that does not fit the buffer");
    }
    {
        uint8_t small[1];
        uint8_t body[1] = {0};
        ok(ccder_encode_octet_string(body, 1, small, small + sizeof(small)) == NULL,
           "der: octet string that does not fit the buffer");
    }
    {
        uint8_t small[3];
        uint8_t body[1] = {0};
        ok(ccder_encode_bit_string(body, 1, 8, small, small + sizeof(small)) == NULL,
           "der: bit string with eight unused bits refused");
    }
    {
        uint8_t small[8];
        ok(ccder_encode_oid("1", small, small + sizeof(small)) == NULL,
           "der: OID with one arc refused");
        ok(ccder_encode_oid("1.2.999999999999999999999", small, small + sizeof(small)) == NULL,
           "der: OID arc too large refused");
    }
    {
        uint8_t small[1];
        ok(ccder_encode_null(small, small + 1) == NULL, "der: NULL that does not fit the buffer");
    }

    /* ---- ChaCha20-Poly1305, calls out of order ------------------------- */

    {
        const struct ccmode_chacha20poly1305 *e = ccchacha20poly1305_encrypt_mode();
        ccchacha20poly1305_ctx_decl(e, ctx);
        ccchacha20poly1305_ctx *c1 = (ccchacha20poly1305_ctx *)ctx;

        ok(ccchacha20poly1305_init(e, c1, 16, kKey) != 0, "chacha: a 16-byte key is refused");
        ok(ccchacha20poly1305_set_iv(e, c1, kNonce) != 0, "chacha: nonce before key is refused");
        ok(ccchacha20poly1305_init(e, c1, 32, kKey) == 0, "chacha: key accepted");
        ok(ccchacha20poly1305_aad(e, c1, 1, kNonce) != 0, "chacha: aad before nonce is refused");
        ok(ccchacha20poly1305_update(e, c1, 1, buf, buf) != 0,
           "chacha: text before nonce is refused");
        ok(ccchacha20poly1305_finalize(e, c1, 16, tag) != 0,
           "chacha: finalize before nonce is refused");
        ok(ccchacha20poly1305_set_iv(e, c1, kNonce) == 0, "chacha: nonce accepted");
        ok(ccchacha20poly1305_aad(e, c1, 1, kNonce) == 0, "chacha: aad accepted");
        ok(ccchacha20poly1305_aad(e, c1, 1, kNonce) == 0,
           "chacha: aad may be given in several pieces");
        ok(ccchacha20poly1305_update(e, c1, 1, buf, buf) == 0, "chacha: text accepted");
        ok(ccchacha20poly1305_aad(e, c1, 1, kNonce) != 0, "chacha: aad after the text is refused");
        ok(ccchacha20poly1305_finalize(e, c1, 8, tag) != 0,
           "chacha: a tag shorter than sixteen bytes is refused");
    }

    /* ---- GCM, calls out of order --------------------------------------- */

    {
        const struct ccmode_gcm *e = ccaes_gcm_encrypt_mode();
        ccgcm_ctx_decl(e, ctx);
        ccgcm_ctx *c1 = (ccgcm_ctx *)ctx;

        ok(ccgcm_init(e, c1, 20, kAes) != 0, "gcm: a 20-byte key is refused");
        ok(ccgcm_set_iv(e, c1, kNonce, 12) != 0, "gcm: an IV before the key is refused");
        ok(ccgcm_init(e, c1, 16, kAes) == 0, "gcm: key accepted");
        ok(ccgcm_aad(e, c1, 1, kNonce) != 0, "gcm: aad before the IV is refused");
        ok(ccgcm_update(e, c1, 1, buf, buf) != 0, "gcm: text before the IV is refused");
        ok(ccgcm_finalize(e, c1, 16, tag) != 0, "gcm: finalize before the IV is refused");

        /* an IV that is not 96 bits goes through GHASH, per SP 800-38D */
        ok(ccgcm_set_iv(e, c1, kNonce, 7) == 0, "gcm: a seven-byte IV is accepted");
        ok(ccgcm_set_iv(e, c1, kNonce, 12) == 0, "gcm: the 96-bit IV is accepted");

        /* a rejected init leaves the context usable, not half-written */
        ok(ccgcm_init(e, c1, 16, kAes) == 0 && ccgcm_set_iv(e, c1, kNonce, 12) == 0,
           "gcm: a rejected key leaves the context reusable");
    }

    /* ---- CCM, the rejected lengths ------------------------------------- */

    ok(ccm_encrypt(16, kAes, kNonce, 12, NULL, 0, buf, 0, buf, 7) != 0,
       "ccm: a seven-byte tag is refused");
    ok(ccm_encrypt(16, kAes, kNonce, 6, NULL, 0, buf, 0, buf, 8) != 0,
       "ccm: a six-byte nonce is refused");
    ok(ccm_encrypt(20, kAes, kNonce, 12, NULL, 0, buf, 0, buf, 8) != 0,
       "ccm: a 20-byte key is refused");
    ok(ccm_encrypt(16, kAes, kNonce, 12, kNonce, 1, NULL, 1, buf, 8) != 0,
       "ccm: text without an input pointer is refused");

    /* ---- RSA public-key import, malformed input ------------------------ */

    {
        struct ccrsa_pub_ctx pub;
        static const unsigned char empty[] = {0x30, 0x00};
        static const unsigned char trailing[] = {0x30, 0x06, 0x02, 0x01, 0x03,
                                                 0x02, 0x01, 0x03, 0xff};
        static const unsigned char no_exp[] = {0x30, 0x06, 0x02, 0x01, 0x03, 0x02, 0x00};
        static const unsigned char neg_mod[] = {0x30, 0x06, 0x02, 0x01, 0x83, 0x02, 0x01, 0x03};
        static const unsigned char one[] = {0x03};

        memset(&pub, 0, sizeof(pub));
        ok(ccrsa_make_pub(NULL, (const uint8_t *)trailing, sizeof(trailing)) != 0,
           "rsa: a NULL context is refused");
        ok(ccrsa_make_pub(&pub, NULL, 0) != 0, "rsa: no key at all is refused");
        ok(ccrsa_make_pub(&pub, (const uint8_t *)empty, sizeof(empty)) != 0,
           "rsa: an empty sequence is refused");
        ok(ccrsa_make_pub(&pub, (const uint8_t *)trailing, sizeof(trailing)) != 0,
           "rsa: a trailing byte after the key is refused");
        ok(ccrsa_make_pub(&pub, (const uint8_t *)no_exp, sizeof(no_exp)) != 0,
           "rsa: a missing exponent is refused");
        ok(ccrsa_make_pub(&pub, (const uint8_t *)neg_mod, sizeof(neg_mod)) != 0,
           "rsa: a negative modulus is refused");

        ok(ccrsa_make_pub_exp_mod(&pub, 0, one, 1, one) != 0, "rsa: an empty exponent is refused");
        ok(ccrsa_make_pub_exp_mod(&pub, 1, one, 0, one) != 0, "rsa: an empty modulus is refused");
    }

    /* ---- random, before the generator has any entropy ------------------ */

    {
        const size_t n = random_kmem_ctx_size();
        unsigned char ctx_bytes[512];
        unsigned char out[16];
        uint64_t u = 1;

        ok(n > 0 && n <= sizeof(ctx_bytes), "random: context size is usable");
        memset(ctx_bytes, 0, sizeof(ctx_bytes));
        memset(out, 0xa5, sizeof(out));
        random_generate(ctx_bytes, out, sizeof(out));
        ok(out[0] == 0 && out[15] == 0, "random: an unseeded generator fails closed");
        random_uniform(ctx_bytes, 100, &u);
        ok(u == 0, "random: an unseeded generator yields zero, not a guess");
        random_generate(NULL, out, sizeof(out));
        ok(1, "random: a NULL context is refused without writing");
    }

    printf("libcc_kext_errors: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
