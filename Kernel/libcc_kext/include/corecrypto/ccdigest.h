/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The digest interface of corecrypto, as the kernel uses it: a
 * `struct ccdigest_info` describes one hash, and `ccdigest_*` drive it over a
 * context the caller sizes with `ccdigest_di_size()`.
 *
 * The layout below is the contract's layout, field for field and macro for
 * macro: a kernel translation unit sizes and fills a `ccdigest_ctx` with the
 * definitions in `Kernel/xnu/EXTERNAL_HEADERS/corecrypto/ccdigest.h` and then
 * calls the functions in this library, so the two must agree or the context
 * is overrun. `Tools/ci/check-corecrypto-contract.sh` compiles this unit
 * against that contract to keep it so.
 *
 * `CCK_MAX_BLOCK`, `CCK_MAX_STATE` and `CCK_MAX_CTX` are ours, not the
 * contract's: a size a context of the widest digest the library does.
 */

#ifndef _CORECRYPTO_CCDIGEST_H_
#define _CORECRYPTO_CCDIGEST_H_

#include <corecrypto/cc.h>

/* Widest block (SHA-512), widest chaining value (SHA-512), and the context
 * size the macros below derive from them. */
#define CCK_MAX_BLOCK 128
#define CCK_MAX_STATE 64
#define CCK_MAX_CTX (CCK_MAX_STATE + sizeof(uint64_t) + CCK_MAX_BLOCK + sizeof(unsigned int))

struct ccdigest_ctx {
    uint8_t state[1];
} CC_ALIGNED(8);

typedef struct ccdigest_ctx *ccdigest_ctx_t;

struct ccdigest_state {
    uint8_t state[1];
} CC_ALIGNED(8);

typedef struct ccdigest_state *ccdigest_state_t;

struct ccdigest_info {
    size_t output_size; /* digest bytes */
    size_t state_size;  /* chaining bytes */
    size_t block_size;  /* compression bytes */
    size_t oid_size;    /* DER bytes of oid, or 0 */
    const unsigned char *oid;
    const void *initial_state; /* state_size bytes of IV */
    void (*compress)(ccdigest_state_t state, size_t nblocks, const void *data);
    void (*final)(const struct ccdigest_info *di, ccdigest_ctx_t ctx, unsigned char *digest);
    const void *impl; /* reserved, as in the contract */
    void (*compress_parallel)(ccdigest_state_t state1, size_t nblocks1, const void *data1,
                              ccdigest_state_t state2, size_t nblocks2, const void *data2);
};

typedef const struct ccdigest_info *(*ccdigest_info_selector_t)(void);

/* The contract sizes a context exactly from its two arguments and uses a VLA
 * for the `_di_` form. This header has no VLA: every context is declared with
 * the width of the widest digest the library implements, which is at least as
 * large as any digest can ask for and costs a few bytes of stack. */
#define ccdigest_ctx_size(_state_size_, _block_size_)                                              \
    ((_state_size_) + sizeof(uint64_t) + (_block_size_) + sizeof(unsigned int))
#define ccdigest_di_size(_di_) (ccdigest_ctx_size((_di_)->state_size, (_di_)->block_size))
#define ccdigest_ctx_decl(_state_size_, _block_size_, _name_)                                      \
    cc_ctx_decl(struct ccdigest_ctx, CCK_MAX_CTX, _name_)
#define ccdigest_ctx_clear(_state_size_, _block_size_, _name_)                                     \
    cc_clear(ccdigest_ctx_size(_state_size_, _block_size_), _name_)
#define ccdigest_di_decl(_di_, _name_) cc_ctx_decl(struct ccdigest_ctx, CCK_MAX_CTX, _name_)
#define ccdigest_di_clear(_di_, _name_) cc_clear(ccdigest_di_size(_di_), _name_)

/* Context field accessors, the same offsets the contract's macros use. */
#define ccdigest_nbits(_di_, _ctx_) (*((uint64_t *)((ccdigest_ctx_t)(_ctx_))->state))
#define ccdigest_state(_di_, _ctx_)                                                                \
    ((ccdigest_state_t)(((ccdigest_ctx_t)(_ctx_))->state + sizeof(uint64_t)))
#define ccdigest_data(_di_, _ctx_)                                                                 \
    (((ccdigest_ctx_t)(_ctx_))->state + (_di_)->state_size + sizeof(uint64_t))
#define ccdigest_num(_di_, _ctx_)                                                                  \
    (*((unsigned int *)(((ccdigest_ctx_t)(_ctx_))->state + (_di_)->state_size + sizeof(uint64_t) + \
                        (_di_)->block_size)))

/* Starts a digest; the context is the caller's ccdigest_di_decl block. */
void ccdigest_init(const struct ccdigest_info *di, ccdigest_ctx_t ctx);
/* Absorbs `len` bytes; any split of the message is allowed. */
void ccdigest_update(const struct ccdigest_info *di, ccdigest_ctx_t ctx, size_t len,
                     const void *data);
/* Pads and writes di->output_size bytes; the context must not be reused. The
 * contract makes this an inline over `di->final`, and so does this header, so
 * that both worlds expose the same call and no symbol in between. */
static inline void ccdigest_final(const struct ccdigest_info *di, ccdigest_ctx_t ctx,
                                  unsigned char *digest)
{
    di->final(di, ctx, digest);
}
/* init, update and final in one call: `bsd/...` uses it for one-shot hashes. */
void ccdigest(const struct ccdigest_info *di, size_t len, const void *data, void *digest);

/* Hashes two equal-sized inputs; the contract declares it, the software
 * implementation runs them one after the other. */
void ccdigest_parallel(const struct ccdigest_info *di, size_t data_nbytes, const void *data1,
                       void *digest1, const void *data2, void *digest2);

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
