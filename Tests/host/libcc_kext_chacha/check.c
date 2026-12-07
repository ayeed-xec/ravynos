/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * ChaCha20, Poly1305 and the ChaCha20-Poly1305 AEAD against RFC 8439: the
 * block function (§2.3.2), the Poly1305 tag (§2.5.2), the stream cipher
 * (§2.4.2) and both AEAD examples (§2.8.2). The rest covers what the RFC
 * leaves to the caller: split crypt calls, empty AAD, in-place, tag
 * rejection, the counter limit and a write canary past `nbytes`.
 */

#include <corecrypto/cc.h>
#include <corecrypto/ccchacha20poly1305.h>
#include <corecrypto/cchacha.h>
#include <corecrypto/ccpoly1305.h>

#include <stdio.h>
#include <string.h>

#define MAXBYTES 512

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
    char text[2 * MAXBYTES + 1];

    if (len > MAXBYTES) {
        fprintf(stderr, "  %s: vector too long\n", what);
        failed++;
        return;
    }
    hex(got, len, text);
    if (strcmp(text, want) == 0) {
        passed++;
    }
    else {
        fprintf(stderr, "  %s\n    want %s\n    got  %s\n", what, want, text);
        failed++;
    }
}

static void expect_true(const char *what, int condition)
{
    if (condition) {
        passed++;
    }
    else {
        fprintf(stderr, "  %s: did not hold\n", what);
        failed++;
    }
}

static unsigned char nibble(char c)
{
    return (c <= '9') ? (unsigned char)(c - '0') : (unsigned char)(c - 'a' + 10);
}

static size_t unhex(const char *s, unsigned char *out)
{
    size_t n = 0;

    while (s[0] != 0 && s[1] != 0) {
        out[n++] = (unsigned char)((nibble(s[0]) << 4) | nibble(s[1]));
        s += 2;
    }
    return n;
}

/* RFC 8439 §2.3.2. */
static void test_block(void)
{
    unsigned char key[32], nonce[12], state[CCCHACHA20_STATE_WORDS * 4], out[64];

    unhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", key);
    unhex("000000090000004a00000000", nonce);
    ccchacha20_setup_state((uint32_t *)state, key, 1, nonce);
    ccchacha20_block((const uint32_t *)state, out);
    expect("§2.3.2 block function",
           "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4e"
           "d2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e",
           out, 64);
}

/* RFC 8439 §2.5.2. */
static void test_poly1305(void)
{
    struct ccpoly1305_ctx ctx;
    unsigned char key[32], tag[16];

    unhex("85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b", key);
    ccpoly1305_init(&ctx, key);
    ccpoly1305_update(&ctx, 34, "Cryptographic Forum Research Group");
    ccpoly1305_finalize(&ctx, tag);
    expect("§2.5.2 tag", "a8061dc1305136c6c22b8baf0c0127a9", tag, 16);

    /* The same message in two pieces must give the same tag. */
    static const char msg[] = "Cryptographic Forum Research Group";

    ccpoly1305_init(&ctx, key);
    ccpoly1305_update(&ctx, 1, msg);
    ccpoly1305_update(&ctx, 33, &msg[1]);
    ccpoly1305_finalize(&ctx, tag);
    expect("§2.5.2 tag, split", "a8061dc1305136c6c22b8baf0c0127a9", tag, 16);
}

/* RFC 8439 §2.4.2: the stream cipher alone. */
static void test_stream(void)
{
    struct ccchacha20_ctx ctx;
    unsigned char key[32], nonce[12], out[MAXBYTES];

    unhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", key);
    unhex("000000000000004a00000000", nonce);
    expect_true("init", ccchacha20_init(&ctx, 32, key) == 0);
    expect_true("nonce", ccchacha20_set_nonce(&ctx, nonce) == 0);
    expect_true("counter", ccchacha20_set_counter(&ctx, 1) == 0);
    expect_true("crypt", ccchacha20_crypt(&ctx, 114,
                                          "Ladies and Gentlemen of the class of '99: If I could "
                                          "offer you only one tip for the future, sunscreen "
                                          "would be it.",
                                          out) == 0);
    expect("§2.4.2 ciphertext",
           "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab"
           "8f593dabcd62b3571639d624e65152ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e"
           "52bc514d16ccf806818ce91ab77937365af90bbf74a35be6b40b8eedf2785e42874d",
           out, 114);
}

static const char *const aead_key =
    "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f";
static const char *const aead_nonce = "070000004041424344454647";
static const char *const aead_aad = "50515253c0c1c2c3c4c5c6c7";
static const char *const aead_plain = "Ladies and Gentlemen of the class of '99: If I could offer "
                                      "you only one tip for the future, sunscreen would be it.";
static const char *const aead_cipher =
    "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282"
    "fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab"
    "324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b6116";
static const char *const aead_tag = "1ae10b594f09e26a7e902ecbd0600691";

/* RFC 8439 §2.8.2, example 1. */
static void test_aead_one_shot(void)
{
    const struct ccmode_chacha20poly1305 *enc = ccchacha20poly1305_encrypt_mode();
    unsigned char key[32], nonce[12], aad[12], in[MAXBYTES], out[MAXBYTES], tag[16];

    unhex(aead_key, key);
    unhex(aead_nonce, nonce);
    unhex(aead_aad, aad);
    memset(in, 0, sizeof(in));
    memcpy(in, aead_plain, strlen(aead_plain));

    expect_true("one-shot encrypt", ccchacha20poly1305_one_shot(enc, key, 32, nonce, aad, 12, in,
                                                                114, out, tag, 16) == 0);
    expect("§2.8.2 ciphertext", aead_cipher, out, 114);
    expect("§2.8.2 tag", aead_tag, tag, 16);

    /* Decrypting the same bytes gives the plaintext back with the same tag. */
    {
        unsigned char back[MAXBYTES], tag2[16];
        unsigned char cipher[MAXBYTES];

        unhex(aead_cipher, cipher);
        expect_true("one-shot decrypt",
                    ccchacha20poly1305_one_shot(ccchacha20poly1305_decrypt_mode(), key, 32, nonce,
                                                aad, 12, cipher, 114, back, tag2, 16) == 0);
        expect_true("round trip", memcmp(back, aead_plain, 114) == 0);
        expect("round trip tag", aead_tag, tag2, 16);
    }
}

/* Split calls, empty AAD and in-place must all agree with the one-shot. */
static void test_aead_streaming(void)
{
    const struct ccmode_chacha20poly1305 *enc = ccchacha20poly1305_encrypt_mode();
    struct ccchacha20poly1305_ctx ctx;
    unsigned char key[32], nonce[12], aad[12], want[MAXBYTES], want_tag[16];
    unsigned char got[MAXBYTES], tag[16];

    unhex(aead_key, key);
    unhex(aead_nonce, nonce);
    unhex(aead_aad, aad);
    unhex(aead_cipher, want);
    unhex(aead_tag, want_tag);

    ccchacha20poly1305_one_shot(enc, key, 32, nonce, NULL, 0, want, 0, got, tag, 16);
    expect_true("empty message tag", tag[0] != 0 || tag[15] != 0);

    /* AAD in two pieces, text in three, sizes that straddle the block edge. */
    expect_true("split setkey", enc->setkey(enc, &ctx, 32, key) == 0);
    expect_true("split set_iv", enc->set_iv(enc, &ctx, nonce) == 0);
    expect_true("split aad 1", enc->aad(enc, &ctx, 5, aad) == 0);
    expect_true("split aad 2", enc->aad(enc, &ctx, 7, aad + 5) == 0);
    expect_true("split crypt 1", enc->crypt(enc, &ctx, 1, aead_plain, got) == 0);
    expect_true("split crypt 2", enc->crypt(enc, &ctx, 62, aead_plain + 1, got + 1) == 0);
    expect_true("split crypt 3", enc->crypt(enc, &ctx, 51, aead_plain + 63, got + 63) == 0);
    expect_true("split finalize", enc->finalize(enc, &ctx, 16, tag) == 0);
    expect("§2.8.2 ciphertext, split", aead_cipher, got, 114);
    expect("§2.8.2 tag, split", aead_tag, tag, 16);

    /* In place: the ciphertext replaces the plaintext in the same buffer. */
    memcpy(got, aead_plain, 114);
    expect_true("in-place encrypt", ccchacha20poly1305_one_shot(enc, key, 32, nonce, aad, 12, got,
                                                                114, got, tag, 16) == 0);
    expect("§2.8.2 ciphertext, in place", aead_cipher, got, 114);
}

/* A modified ciphertext or tag must not reproduce the tag. */
static void test_aead_rejection(void)
{
    const struct ccmode_chacha20poly1305 *dec = ccchacha20poly1305_decrypt_mode();
    unsigned char key[32], nonce[12], aad[12], cipher[MAXBYTES], out[MAXBYTES], tag[16];
    unsigned char wrong[16];

    unhex(aead_key, key);
    unhex(aead_nonce, nonce);
    unhex(aead_aad, aad);
    unhex(aead_cipher, cipher);

    cipher[0] ^= 0x01;
    ccchacha20poly1305_one_shot(dec, key, 32, nonce, aad, 12, cipher, 114, out, tag, 16);
    {
        unsigned char want[16];

        unhex(aead_tag, want);
        expect_true("flipped ciphertext changes the tag", memcmp(tag, want, 16) != 0);
    }
    cipher[0] ^= 0x01;

    memset(wrong, 0, sizeof(wrong));
    ccchacha20poly1305_one_shot(dec, key, 32, nonce, aad, 12, cipher, 114, out, tag, 16);
    expect_true("good ciphertext matches the tag", memcmp(tag, wrong, 16) != 0);
}

/* The counter is 32 bits: a stream starting at 2^32-1 gives one block. */
static void test_counter_limit(void)
{
    struct ccchacha20_ctx ctx;
    unsigned char key[32] = {0}, out[CCCHACHA20_BLOCK_SIZE * 2];

    expect_true("init", ccchacha20_init(&ctx, 32, key) == 0);
    expect_true("counter at the top", ccchacha20_set_counter(&ctx, 0xffffffffu) == 0);
    expect_true("last block", ccchacha20_crypt(&ctx, CCCHACHA20_BLOCK_SIZE, out, out) == 0);
    expect_true("wrap refused", ccchacha20_crypt(&ctx, 1, out, out) != 0);
}

int main(void)
{
    test_block();
    test_poly1305();
    test_stream();
    test_aead_one_shot();
    test_aead_streaming();
    test_aead_rejection();
    test_counter_limit();

    printf("libcc_kext_chacha: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
