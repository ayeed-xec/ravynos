/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The digest family of libcc_kext against published vectors: FIPS 180-4's
 * one-block and multi-block examples, so a wrong padding or bit count shows up
 * as a mismatch rather than as a plausible-looking hash.
 */

#include <corecrypto/cc.h>
#include <corecrypto/ccdigest.h>
#include <corecrypto/ccsha.h>

#include <stdio.h>
#include <string.h>

static int failed;
static int passed;

static void
hex(const unsigned char *in, size_t len, char *out)
{
	static const char digits[] = "0123456789abcdef";

	for (size_t i = 0; i < len; i++) {
		out[2 * i] = digits[in[i] >> 4];
		out[2 * i + 1] = digits[in[i] & 0xf];
	}
	out[2 * len] = 0;
}

static void
expect(const char *what, const char *want, const unsigned char *got,
    size_t len)
{
	char text[2 * 64 + 1];

	hex(got, len, text);
	if (strcmp(text, want) == 0) {
		passed++;
	} else {
		fprintf(stderr, "  %s\n    want %s\n    got  %s\n", what, want,
		    text);
		failed++;
	}
}

static void
digest(const struct ccdigest_info *di, const char *text, const char *want)
{
	unsigned char out[64];

	ccdigest(di, strlen(text), text, out);
	expect(di->name, want, out, di->output_size);
}

/* The same input fed in awkward pieces must give the same digest. */
static void
piecewise(const struct ccdigest_info *di, const char *text, const char *want)
{
	static const size_t sizes[] = { 1, 3, 17, 64, 129 };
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

int
main(void)
{
	digest(&ccsha1_di, "abc",
	    "a9993e364706816aba3e25717850c26c9cd0d89d");
	digest(&ccsha1_di, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
	    "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
	digest(&ccsha256_di, "abc",
	    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	digest(&ccsha256_di, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
	    "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	digest(&ccsha384_di, "abc",
	    "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed"
	    "8086072ba1e7cc2358baeca134c825a7");
	digest(&ccsha512_di, "abc",
	    "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
	    "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
	digest(&ccsha512_di,
	    "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
	    "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
	    "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
	    "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909");

	piecewise(&ccsha1_di,
	    "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
	    "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
	piecewise(&ccsha256_di,
	    "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
	    "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	piecewise(&ccsha512_di, "abc",
	    "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
	    "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");

	/* cc_cmp_safe: 0 when equal, 1 on any difference, including length-
	 * identical buffers that differ in the last byte. */
	{
		const char a[] = "0123456789";
		const char b[] = "0123456789";
		const char c[] = "0123456788";

		if (cc_cmp_safe(sizeof(a) - 1, a, b) != 0) {
			fprintf(stderr, "  cc_cmp_safe: equal buffers\n");
			failed++;
		} else if (cc_cmp_safe(sizeof(a) - 1, a, c) != 1) {
			fprintf(stderr, "  cc_cmp_safe: differing buffers\n");
			failed++;
		} else {
			passed += 2;
		}
	}

	/* cc_clear zeroes exactly what it is given and nothing past it. */
	{
		unsigned char buf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
		static const unsigned char want[8] = { 0, 0, 0, 0, 5, 6, 7, 8 };

		cc_clear(4, buf);
		if (memcmp(buf, want, sizeof(want)) != 0) {
			fprintf(stderr, "  cc_clear: cleared too much or too little\n");
			failed++;
		} else {
			passed++;
		}
	}

	if (failed != 0) {
		printf("libcc_kext: %d passed, %d failed\n", passed, failed);
		return 1;
	}
	printf("libcc_kext: %d passed, 0 failed\n", passed);
	return 0;
}
