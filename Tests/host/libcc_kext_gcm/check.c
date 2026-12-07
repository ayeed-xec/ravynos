/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * AES-GCM against the NIST SP 800-38D example vectors (the same cases appear
 * in the GCM specification's Appendix B): a 96-bit IV, a non-96-bit IV that
 * goes through the GHASH-derived J0, empty plaintext, empty AAD, partial AAD
 * and multi-block data. Encryption and decryption are both checked, streaming
 * calls are checked against one-shot, and tag verification must reject a
 * flipped tag bit and a flipped ciphertext bit.
 */

#include <corecrypto/cc.h>
#include <corecrypto/ccgcm.h>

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
    char text[2 * 128 + 1];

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

static size_t unhex(const char *text, unsigned char *out)
{
    size_t len = strlen(text) / 2;

    for (size_t i = 0; i < len; i++) {
        out[i] = (unsigned char)(nibble(text[2 * i]) << 4 | nibble(text[2 * i + 1]));
    }
    return len;
}

#define MAXBYTES 128

/*
 * Encrypt and decrypt one vector with ccgcm_one_shot. `pt` and `ct` are hex,
 * so their lengths tell the two directions apart; the tag is checked both
 * ways. Four checks per case.
 */
static void test_case(const char *name, const char *key_hex, const char *iv_hex,
                      const char *aad_hex, const char *pt_hex, const char *ct_hex,
                      const char *tag_hex)
{
    const struct ccmode_gcm *enc = ccaes_gcm_encrypt_mode();
    const struct ccmode_gcm *dec = ccaes_gcm_decrypt_mode();
    unsigned char key[MAXBYTES], iv[MAXBYTES], aad[MAXBYTES];
    unsigned char pt[MAXBYTES], ct[MAXBYTES];
    unsigned char out[MAXBYTES];
    unsigned char got_tag[CCGCM_TAG_SIZE];
    size_t key_len = unhex(key_hex, key);
    size_t iv_len = unhex(iv_hex, iv);
    size_t aad_len = unhex(aad_hex, aad);
    size_t pt_len = unhex(pt_hex, pt);
    size_t ct_len = unhex(ct_hex, ct);
    char what[96];

    snprintf(what, sizeof(what), "%s: encrypt", name);
    expect_true(what, ccgcm_one_shot(enc, key, key_len, iv, iv_len, aad, aad_len, pt, pt_len, out,
                                     got_tag, CCGCM_TAG_SIZE) == 0);
    expect(what, ct_hex, out, ct_len);

    snprintf(what, sizeof(what), "%s: encrypt tag", name);
    expect(what, tag_hex, got_tag, CCGCM_TAG_SIZE);

    snprintf(what, sizeof(what), "%s: decrypt", name);
    expect_true(what, ccgcm_one_shot(dec, key, key_len, iv, iv_len, aad, aad_len, ct, ct_len, out,
                                     got_tag, CCGCM_TAG_SIZE) == 0);
    expect(what, pt_hex, out, pt_len);

    snprintf(what, sizeof(what), "%s: decrypt tag", name);
    expect(what, tag_hex, got_tag, CCGCM_TAG_SIZE);
}

/* Test case 3's 96-bit IV, multi-block plaintext and empty AAD. */
static const char tc3_key[] = "feffe9928665731c6d6a8f9467308308";
static const char tc3_iv[] = "cafebabefacedbaddecaf888";
static const char tc3_pt[] = "d9313225f88406e5a55909c5aff5269a"
                             "86a7a9531534f7da2e4c303d8a318a72"
                             "1c3c0c95956809532fcf0e2449a6b525"
                             "b16aedf5aa0de657ba637b391aafd255";
static const char tc3_ct[] = "42831ec2217774244b7221b784d0d49c"
                             "e3aa212f2c02a4e035c17e2329aca12e"
                             "21d514b25466931c7d8f6a5aac84aa05"
                             "1ba30b396a0aac973d58e091473f5985";
static const char tc3_tag[] = "4d5c2af327cd64a62cf35abd2ba6fab4";

/* The same data driven through streaming calls in awkward pieces. */
static void test_streaming(void)
{
    const struct ccmode_gcm *enc = ccaes_gcm_encrypt_mode();
    static const size_t aad_chunks[] = {7, 13};
    static const size_t pt_chunks[] = {5, 1, 16, 7, 13, 18};
    unsigned char key[MAXBYTES], iv[MAXBYTES], aad[MAXBYTES], pt[MAXBYTES];
    unsigned char out[MAXBYTES];
    unsigned char tag[CCGCM_TAG_SIZE];
    size_t key_len = unhex(tc3_key, key);
    size_t iv_len = unhex(tc3_iv, iv);
    size_t aad_len = unhex("feedfacedeadbeeffeedfacedeadbeefabaddad2", aad);
    size_t pt_len = 60; /* test case 4's plaintext */
    size_t got = 0;
    size_t off = 0;
    int ok = 1;
    const char *tc4_ct = "42831ec2217774244b7221b784d0d49c"
                         "e3aa212f2c02a4e035c17e2329aca12e"
                         "21d514b25466931c7d8f6a5aac84aa05"
                         "1ba30b396a0aac973d58e091";
    const char *tc4_tag = "5bc94fbc3221a5db94fae95ae7121a47";

    ccgcm_ctx_decl(enc, ctx);

    ok &= ccgcm_init(enc, ctx, key_len, key) == 0;
    ok &= ccgcm_set_iv(enc, ctx, iv, iv_len) == 0;
    for (size_t i = 0; i < sizeof(aad_chunks) / sizeof(aad_chunks[0]); i++) {
        ok &= ccgcm_aad(enc, ctx, aad_chunks[i], aad + off) == 0;
        off += aad_chunks[i];
    }
    if (off != aad_len) {
        ok = 0;
    }

    /* Test case 4's plaintext is the first 60 bytes of test case 3's. */
    unhex(tc3_pt, pt);
    off = 0;
    for (size_t i = 0; i < sizeof(pt_chunks) / sizeof(pt_chunks[0]); i++) {
        ok &= ccgcm_update(enc, ctx, pt_chunks[i], pt + off, out + got) == 0;
        off += pt_chunks[i];
        got += pt_chunks[i];
    }
    if (off != pt_len) {
        ok = 0;
    }
    ok &= ccgcm_finalize(enc, ctx, CCGCM_TAG_SIZE, tag) == 0;
    expect_true("streaming: calls succeeded", ok);
    expect("streaming: ciphertext", tc4_ct, out, got);
    expect("streaming: tag", tc4_tag, tag, CCGCM_TAG_SIZE);
}

/* Truncated tags are a prefix of the full tag (SP 800-38D allows 96..128 bits). */
static void test_truncated_tag(void)
{
    const struct ccmode_gcm *enc = ccaes_gcm_encrypt_mode();
    unsigned char key[MAXBYTES], iv[MAXBYTES], pt[MAXBYTES], out[MAXBYTES], tag[CCGCM_TAG_SIZE];
    size_t key_len = unhex(tc3_key, key);
    size_t iv_len = unhex(tc3_iv, iv);
    size_t pt_len = unhex(tc3_pt, pt);

    expect_true("truncated: encrypt", ccgcm_one_shot(enc, key, key_len, iv, iv_len, NULL, 0, pt,
                                                     pt_len, out, tag, 12) == 0);
    expect("truncated: 96-bit tag", "4d5c2af327cd64a62cf35abd", tag, 12);
}

/* Iterate the decryption tag against a received tag with cc_cmp_safe. */
static void test_tag_rejection(void)
{
    const struct ccmode_gcm *dec = ccaes_gcm_decrypt_mode();
    unsigned char key[MAXBYTES], iv[MAXBYTES], aad[MAXBYTES], ct[MAXBYTES];
    unsigned char want_tag[MAXBYTES], got_tag[CCGCM_TAG_SIZE], plain[MAXBYTES];
    size_t key_len = unhex("feffe9928665731c6d6a8f9467308308", key);
    size_t iv_len = unhex("cafebabefacedbaddecaf888", iv);
    size_t aad_len = unhex("feedfacedeadbeeffeedfacedeadbeefabaddad2", aad);
    size_t ct_len = unhex("42831ec2217774244b7221b784d0d49c"
                          "e3aa212f2c02a4e035c17e2329aca12e"
                          "21d514b25466931c7d8f6a5aac84aa05"
                          "1ba30b396a0aac973d58e091",
                          ct);
    int ok;

    unhex("5bc94fbc3221a5db94fae95ae7121a47", want_tag);

    ok = ccgcm_one_shot(dec, key, key_len, iv, iv_len, aad, aad_len, ct, ct_len, plain, got_tag,
                        CCGCM_TAG_SIZE);
    expect_true("reject: decrypt succeeded", ok == 0);
    expect_true("reject: genuine tag accepted",
                cc_cmp_safe(CCGCM_TAG_SIZE, got_tag, want_tag) == 0);

    want_tag[0] ^= 0x01;
    expect_true("reject: flipped tag bit refused",
                cc_cmp_safe(CCGCM_TAG_SIZE, got_tag, want_tag) != 0);
    want_tag[0] ^= 0x01;

    ct[0] ^= 0x01;
    ok = ccgcm_one_shot(dec, key, key_len, iv, iv_len, aad, aad_len, ct, ct_len, plain, got_tag,
                        CCGCM_TAG_SIZE);
    expect_true("reject: flipped ciphertext decrypt completes", ok == 0);
    expect_true("reject: flipped ciphertext bit refused",
                cc_cmp_safe(CCGCM_TAG_SIZE, got_tag, want_tag) != 0);
}

int main(void)
{
    /* SP 800-38D / GCM specification Appendix B test cases 1, 2, 3, 4, 5. */
    test_case("tc1 empty AAD and text", "00000000000000000000000000000000",
              "000000000000000000000000", "", "", "", "58e2fccefa7e3061367f1d57a4e7455a");
    test_case("tc2 one block", "00000000000000000000000000000000", "000000000000000000000000", "",
              "00000000000000000000000000000000", "0388dace60b6a392f328c2b971b2fe78",
              "ab6e47d42cec13bdf53a67b21257bddf");
    test_case("tc3 multi-block", tc3_key, tc3_iv, "", tc3_pt, tc3_ct, tc3_tag);
    test_case("tc4 partial AAD", "feffe9928665731c6d6a8f9467308308", "cafebabefacedbaddecaf888",
              "feedfacedeadbeeffeedfacedeadbeefabaddad2",
              "d9313225f88406e5a55909c5aff5269a"
              "86a7a9531534f7da2e4c303d8a318a72"
              "1c3c0c95956809532fcf0e2449a6b525"
              "b16aedf5aa0de657ba637b39",
              "42831ec2217774244b7221b784d0d49c"
              "e3aa212f2c02a4e035c17e2329aca12e"
              "21d514b25466931c7d8f6a5aac84aa05"
              "1ba30b396a0aac973d58e091",
              "5bc94fbc3221a5db94fae95ae7121a47");
    /* 64-bit IV: J0 comes from GHASH, not the 96-bit shortcut. */
    test_case("tc5 non-96-bit IV", "feffe9928665731c6d6a8f9467308308", "cafebabefacedbad",
              "feedfacedeadbeeffeedfacedeadbeefabaddad2",
              "d9313225f88406e5a55909c5aff5269a"
              "86a7a9531534f7da2e4c303d8a318a72"
              "1c3c0c95956809532fcf0e2449a6b525"
              "b16aedf5aa0de657ba637b39",
              "61353b4c2806934a777ff51fa22a4755"
              "699b2a714fcdc6f83766e5f97b6c7423"
              "73806900e49f24b22b097544d4896b42"
              "4989b5e1ebac0f07c23f4598",
              "3612d2e79e3b0785561be14aaca2fccb");

    test_streaming();
    test_truncated_tag();
    test_tag_rejection();

    if (passed + failed != 40) {
        fprintf(stderr, "  expected 40 checks, ran %d\n", passed + failed);
        failed++;
    }
    printf("libcc_kext_gcm: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
