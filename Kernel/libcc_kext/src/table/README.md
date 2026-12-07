<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# g_crypto_funcs inventory (M8, first half)

`register_crypto.h` defines `struct crypto_functions_t` with **56 fields**.
This table maps each field to what `Kernel/libcc_kext` provides. "This change"
marks an accessor added in `src/table/modes_compat.c`, declared in
`include/corecrypto/ccmode_compat.h` (no frozen header was edited).

`g_crypto_funcs.c` was **not written**: 21 fields are still NULL, and the
design forbids a table with holes.

## Fields that are filled (35)

| Group | Fields | Provided by |
|---|---|---|
| digest | ccdigest_init, ccdigest_update, ccdigest_final, ccdigest | `ccdigest.h` / `src/digest/ccdigest.c` |
| digest info | ccmd5_di, ccsha1_di, ccsha256_di, ccsha384_di, ccsha512_di | `ccmd5.h`, `ccsha.h`, `ccsha3.h` |
| hmac | cchmac_init, cchmac_update, cchmac_final, cchmac | `cchmac.h` / `src/mac/hmac.c` |
| AES | ccaes_ecb_encrypt, ccaes_ecb_decrypt, ccaes_cbc_encrypt, ccaes_cbc_decrypt, ccaes_ctr, ccaes_xts_encrypt, ccaes_xts_decrypt, ccaes_gcm_encrypt, ccaes_gcm_decrypt | `ccaes.h`, `ccxts.h`, `ccgcm.h` mode accessors (`_mode()`) |
| GCM helpers | ccgcm_init_with_iv, ccgcm_inc_iv | **this change**: `ccgcm_init_with_iv`, `ccgcm_inc_iv` |
| DES | ccdes_ecb_encrypt, ccdes_ecb_decrypt, ccdes_cbc_encrypt, ccdes_cbc_decrypt | **this change**: `ccdes_*_mode()` over `ccdes.c` |
| DES key | ccdes_key_is_weak, ccdes_key_set_odd_parity | `ccdes.h` |
| 3DES | cctdes_ecb_encrypt, cctdes_ecb_decrypt, cctdes_cbc_encrypt, cctdes_cbc_decrypt | **this change**: `cctdes_*_mode()` over `ccdes.c` |
| RSA | ccrsa_verify_pkcs1v15 | `ccrsa.h` / `src/rsa/rsa.c` |

(25 of these existed before this change; 10 are the DES/3DES mode accessors
and the two GCM helpers added here.)

## Fields still missing (21)

| Field | Why it is not a wrapper |
|---|---|
| ccchacha20poly1305_fns | library exposes `ccmode_chacha20poly1305` (`ccchacha20poly1305_encrypt_mode()`), not Apple's `struct ccchacha20poly1305_fns` vtable with `info()`; a bridge would be a new layer, not an accessor |
| ccpad_cts3_encrypt, ccpad_cts3_decrypt | our `ccpad_cts3_*` take `(mode, cts3_ctx, nbytes, in, out)`; the table type takes `(mode, cbc_key, cbc_iv, nbytes, in, out)` — 5 vs 6 arguments, different context shape |
| ccrng_fn | table type returns `struct ccrng_state *(*)(int *error)`; `ccrng_get()` takes no error argument |
| ccrsa_make_pub | no `ccrsa_make_pub` in `ccrsa.h`; only `ccrsa_pub_ctx_init` (raw modulus) and verify |
| random_generate, random_uniform, random_kmem_ctx_size, random_kmem_init | the `crypto_random_*` API is absent; `ccrand.h` offers `ccrng_get/generate/uniform` with different signatures |
| crypto_digest_ctx_size, crypto_digest_init, crypto_digest_update, crypto_digest_final, crypto_digest | no algorithm-dispatch (`crypto_digest_alg_t`) layer in the library |
| crypto_hmac_ctx_size, crypto_hmac_di_size, crypto_hmac_init, crypto_hmac_update, crypto_hmac_final, crypto_hmac_oneshot, crypto_hmac_verify | same: no `crypto_hmac_*` dispatch layer |

## Notes

- GCM context is caller-owned; `ccgcm_init_with_iv` is `setkey` + 96-bit
  `set_iv`, and `ccgcm_inc_iv` increments the rightmost 32 bits of the counter
  block and copies the new block into the caller's 16-byte buffer.
- DES/3DES `cbc` modes take the IV buffer the caller supplies; our
  `ccmode_cbc` declares it `const void *`, so the shim casts it back to the
  `void *` that `ccdes_cbc_*` (correctly) advances.
- Test: `Tests/host/libcc_kext_table` asserts the 8 accessors are non-NULL,
  pairwise distinct, correctly sized, and agree with `ccdes.c`; it also drives
  both GCM helpers. It does not compile `register_crypto.h` (that header cannot
  be built on the Linux host), so it cannot assert table completeness yet.
