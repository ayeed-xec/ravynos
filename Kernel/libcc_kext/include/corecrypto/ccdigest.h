/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The digest interface of corecrypto, as the kernel uses it: a
 * `struct ccdigest_info` describes one hash, and `ccdigest_*` drive it over a
 * context the caller sizes with `ccdigest_di_size()`. The layout of
 * `struct ccdigest_ctx` is ours; callers only ever name the macros below.
 */

#ifndef _CORECRYPTO_CCDIGEST_H_
#define _CORECRYPTO_CCDIGEST_H_

#include <corecrypto/cc.h>

#define CCK_MAX_BLOCK 128
#define CCK_MAX_STATE 64

struct ccdigest_info {
    size_t output_size; /* digest bytes */
    size_t state_size;  /* chaining bytes */
    size_t block_size;  /* compression bytes */
    void (*compress)(void *state, size_t nblocks, const void *data);
    void (*init)(void *state);
    void (*final)(void *state, unsigned char *out);
    const unsigned char *initial_state;
    const char *name;
    /* MD5 alone writes the bit length little-endian (RFC 1321 §3.2). */
    unsigned le_length;
};

/* The caller's context: state, buffered block, byte count, buffered bytes. */
struct ccdigest_ctx {
    uint64_t nbits;
    size_t index;
    unsigned char buf[CCK_MAX_BLOCK];
    unsigned char state[CCK_MAX_STATE] CC_ALIGNED(8);
};

typedef struct ccdigest_ctx *ccdigest_ctx_t;
typedef void *ccdigest_state_t;

#define ccdigest_di_size(di) ((size_t)sizeof(struct ccdigest_ctx))
#define ccdigest_di_decl(di, name) unsigned char name[sizeof(struct ccdigest_ctx)] CC_ALIGNED(8)
#define ccdigest_ctx_decl(di, name) ccdigest_di_decl(di, name)

#define ccdigest_num(di, ctx) ((ctx)->index)
#define ccdigest_data(di, ctx) ((ctx)->buf)

/* Starts a digest; the context is the caller's ccdigest_di_decl block. */
void ccdigest_init(const struct ccdigest_info *di, struct ccdigest_ctx *ctx);
/* Absorbs `len` bytes; any split of the message is allowed. */
void ccdigest_update(const struct ccdigest_info *di, struct ccdigest_ctx *ctx, size_t len,
                     const void *data);
/* Writes di->output_size bytes; the context must not be reused afterwards. */
void ccdigest_final(const struct ccdigest_info *di, struct ccdigest_ctx *ctx,
                    unsigned char *digest);
/* init, update and final in one call: `bsd/...` uses it for one-shot hashes. */
void ccdigest(const struct ccdigest_info *di, size_t len, const void *data, unsigned char *digest);

/*
 * The DER encoding of each digest's OID, tag and length included, at the names
 * XNU names them (register_crypto.h, chunklist.c). A verification call names
 * its digest this way rather than by descriptor.
 */
#define OID_DEF(_VALUE_) ((const unsigned char *)_VALUE_)
#define CC_DIGEST_OID_MD5 OID_DEF("\x06\x08\x2A\x86\x48\x86\xF7\x0D\x02\x05")
#define CC_DIGEST_OID_SHA1 OID_DEF("\x06\x05\x2b\x0e\x03\x02\x1a")
#define CC_DIGEST_OID_SHA224 OID_DEF("\x06\x09\x60\x86\x48\x01\x65\x03\x04\x02\x04")
#define CC_DIGEST_OID_SHA256 OID_DEF("\x06\x09\x60\x86\x48\x01\x65\x03\x04\x02\x01")
#define CC_DIGEST_OID_SHA384 OID_DEF("\x06\x09\x60\x86\x48\x01\x65\x03\x04\x02\x02")
#define CC_DIGEST_OID_SHA512 OID_DEF("\x06\x09\x60\x86\x48\x01\x65\x03\x04\x02\x03")

#endif /* _CORECRYPTO_CCDIGEST_H_ */
