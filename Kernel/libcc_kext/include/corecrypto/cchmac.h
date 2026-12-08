/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * HMAC (RFC 2104) over a `struct ccdigest_info`, in the shape XNU calls it:
 * `cchmac_di_decl(di, name)` at `bsd/netinet/flow_divert.c:608` and
 * `cchmac_ctx_decl(di->state_size, name)` at `bsd/net/necp.c:1895`. Both name
 * the same context, so both macros take a size and ignore it: this context is
 * one fixed layout, large enough for the widest digest block.
 */

#ifndef _CORECRYPTO_CCHMAC_H_
#define _CORECRYPTO_CCHMAC_H_

#include <corecrypto/ccdigest.h>

/* The two digest contexts are declared as storage of the widest context the
 * library can produce, because `struct ccdigest_ctx` is the contract's opaque
 * one-byte type and cannot be held by value. */
struct cchmac_ctx {
    unsigned char inner[CCK_MAX_CTX] CC_ALIGNED(8);
    unsigned char outer[CCK_MAX_CTX] CC_ALIGNED(8);
    unsigned char opad[CCK_MAX_BLOCK];
};

typedef struct cchmac_ctx *cchmac_ctx_t;

#define cchmac_ctx_decl(_size_, _name_)                                                            \
    unsigned char _name_[sizeof(struct cchmac_ctx)] CC_ALIGNED(8)
#define cchmac_di_decl(di, name) cchmac_ctx_decl((di)->state_size, name)
#define cchmac_di_size(di) ((size_t)sizeof(struct cchmac_ctx))

void cchmac_init(const struct ccdigest_info *di, struct cchmac_ctx *ctx, size_t key_len,
                 const void *key);
void cchmac_update(const struct ccdigest_info *di, struct cchmac_ctx *ctx, size_t data_len,
                   const void *data);
/* Writes the final MAC; `mac` receives di->output_size bytes. */
void cchmac_final(const struct ccdigest_info *di, struct cchmac_ctx *ctx, unsigned char *mac);
void cchmac(const struct ccdigest_info *di, size_t key_len, const void *key, size_t data_len,
            const void *data, unsigned char *mac);

#endif /* _CORECRYPTO_CCHMAC_H_ */
