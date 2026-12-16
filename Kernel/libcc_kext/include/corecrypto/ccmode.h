/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * The aggregate mode header, at the name XNU includes: <corecrypto/ccmode.h>.
 *
 * Apple's file of this name gathers every mode header it ships. This one gathers
 * the modes this library implements, so a translation unit that includes
 * <corecrypto/ccmode.h> gets the mode structures this library's accessors
 * return, and not a second, incompatible definition of the same names from the
 * vendored header. Modes this library does not implement (SIV) are absent by
 * design; a caller that needs one does not get a stub here.
 */

#ifndef _CORECRYPTO_CCMODE_H_
#define _CORECRYPTO_CCMODE_H_

#include <corecrypto/ccaes.h>         /* ccmode_ecb, ccmode_cbc, ccmode_ctr */
#include <corecrypto/ccccm.h>         /* ccmode_ccm */
#include <corecrypto/ccgcm.h>         /* ccmode_gcm, ccgcm_ctx */
#include <corecrypto/ccmode_compat.h> /* the DES mode accessors, ccgcm_init_with_iv */
#include <corecrypto/ccpad.h>         /* ccpad_cts3 */
#include <corecrypto/ccwrap.h>        /* ccmode_kw */
#include <corecrypto/ccxts.h>         /* ccmode_xts */

/*
 * The context-declaration macros the kernel's own mode users size their
 * contexts with: `libkern/libkern/crypto/aes.h` declares `aes_decrypt_ctx` with
 * `cccbc_ctx_decl()`, and `bsd/dev/random`, `osfmk/kern/kcdata` and the XTS
 * users name the rest. Apple's `ccmode.h` carried them; ours did not, so every
 * one of those declarations expanded to an undeclared identifier.
 *
 * The type is a pointer typedef, as in the contract: `cc_ctx_n()` divides by its
 * size, so an array of pointers gives the requested bytes rounded up to 8, and
 * `cc_ctx_decl()` yields one member declaration valid at block scope and inside
 * a struct. The pointed-to types stay incomplete — the macros only need their
 * size, and this library's accessors do not allocate them.
 */
typedef struct ccecb_ctx *ccecb_ctx_t;
typedef struct ccecb_ctx ccecb_ctx;
typedef struct cccbc_ctx *cccbc_ctx_t;
typedef struct cccbc_iv *cccbc_iv_t;

#define ccecb_ctx_n(_size_) cc_ctx_n(struct ccecb_ctx *, (_size_))
#define ccecb_ctx_decl(_size_, _name_) cc_ctx_decl(struct ccecb_ctx *, (_size_), _name_)
#define cccbc_ctx_n(_size_) cc_ctx_n(struct cccbc_ctx *, (_size_))
#define cccbc_ctx_decl(_size_, _name_) cc_ctx_decl(struct cccbc_ctx *, (_size_), _name_)
/* CTR's context carries the key schedule plus one keystream block and the
 * position inside it, so it is its own structure rather than the CBC one. */
#define ccctr_ctx_decl(_size_, _name_) cc_ctx_decl(struct ccaes_ctr_ctx *, (_size_), _name_)
#define cccbc_ctx_clear(_size_, _name_) cc_clear((_size_), (_name_))
/* Apple's contract: `cccbc_iv_n` is the IV length in bytes, read from the mode
 * the caller already holds, and `cccbc_iv_decl` takes that length. */
#define cccbc_iv_n(_mode_) ((_mode_)->block_size)
#define cccbc_iv_decl(_size_, _name_) cc_ctx_decl(struct cccbc_iv *, (_size_), _name_)
/* CTR sizes its context and its counter block through the mode, as ECB and CBC
 * do; Apple's callers name these three the same way. */
#define ccctr_context_size(_mode_) ((_mode_)->size)
#define ccctr_block_size(_mode_) ((_mode_)->block_size)
#define ccctr_iv_n(_mode_) ((_mode_)->block_size)
#define ccctr_iv_decl(_size_, _name_) cc_ctx_decl(struct cccbc_iv *, (_size_), _name_)

/*
 * The size accessors callers put their allocations and the IV length through.
 * Each reads the field the mode structure already carries, so a mode's own
 * numbers stay the only source of truth.
 */
#define ccecb_block_size(_mode_) ((_mode_)->block_size)
#define ccecb_context_size(_mode_) ((_mode_)->size)
#define cccbc_block_size(_mode_) ((_mode_)->block_size)
#define cccbc_context_size(_mode_) ((_mode_)->size)
#define cccbc_iv_clear(_size_, _name_) cc_clear((_size_), (_name_))

#endif /* _CORECRYPTO_CCMODE_H_ */
