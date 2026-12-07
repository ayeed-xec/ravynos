<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# libcc_kext — constant-time audit

Per-module audit required by `LIBCC_KEXT.md` item 3, from reading the current
tree. No dudect binary or harness is vendored, and **no dudect measurement
exists yet**; the plan is at the end. "Constant-time by construction" is a
source-level claim, not a measured result.

## Summary

Variable-time on secret data: AES (core, key schedule, every AES-based mode),
DES/3DES, CMAC's subkey doubling, DER value parsing, and `ccrng_uniform`'s
rejection loop. All other modules below are constant-time by construction
with respect to secrets, subject to the missing measurements.

## Digests: SHA-1, SHA-224/256, SHA-384/512, MD5

- `sha1.c:41` (`if (i < 20)`), `sha2.c:84` and `md5.c:58` branch only on the
  public round index. Message bytes are never a table or branch index; there
  are no S-boxes. `ccdigest.c` padding branches only on message length.
- **Verdict: constant-time by construction.** No table-free path needed.

## SHA-3 / SHAKE

- `sha3.c` and `keccak.c` use fixed iteration counts and fixed lane indices;
  no branch or memory index depends on the message.
- **Verdict: constant-time by construction.**

## HMAC

- `hmac.c:23,28` branch on `key_len` and hash the key when it exceeds the
  block; key length is public. `hmac.c:32` writes a fixed block-size pad.
  Key bytes only feed the digest's XOR/compression.
- **Verdict: constant-time by construction** (inherits the digest).

## AES core

- `aes_core.c:17,36` hold the forward/inverse S-boxes as `static const`
  256-byte tables, indexed by state bytes in `sub_bytes`
  (`aes_core.c:131-135`). State is plaintext/ciphertext-derived, i.e. secret
  during encryption.
- Key expansion indexes the same `sbox` with key-derived bytes
  (`aes_core.c:102-105,111-114`), so the key schedule is table-driven too.
  `xtime`/`gmul` branch on data bits (`aes_core.c:61-72`), and
  `inv_mix_columns` calls `gmul` (`aes_core.c:198-205`).
- Risk: cache- and branch-timing attacks on AES can recover the key.
  **Verdict: variable-time: secret-indexed S-box plus data-dependent
  branches.** There is no bitsliced/table-free path here. Highest priority.

## AES modes: ECB, CBC, CTR, XTS, CTS3

- `ecb_cbc_ctr.c:31-72`, `xts.c:98-129` and `pad_cts3.c:60-160` loop on public
  block/length counts. XTS's `if (carry)` (`xts.c:25`) is on the public tweak
  and `if (decrypt)` (`xts.c:39`) is a public mode flag.
- All call `ccaes_encrypt_block`/`ccaes_decrypt_block` and inherit the AES
  table leak.
- **Verdict: variable-time: inherited from AES.** No mode-specific secret
  index or comparison was found.

## GHASH / GCM

- `ghash.c:38-58` multiplies bit-serially with arithmetic masks; the
  reduction carry is `(uint64_t)0 - (vl & 1u)`, not a branch, and the only
  ternary (`i < 64`) is on the loop counter. No 4-bit tables. GHASH is
  **constant-time by construction**.
- GCM confidentiality runs on AES, so it inherits the AES leak.
  `gcm_finalize` only writes the tag (`gcm.c:211-243`); neither the core nor
  `ccgcm_one_shot_impl` (`gcm.c:273-293`) compares a received tag, so callers
  must use `cc_cmp_safe` themselves. A caller-side `memcmp` would be an
  early-exit oracle outside this library.
- **Verdict: GHASH constant-time; GCM variable-time through AES.**

## ChaCha20-Poly1305

- `chacha20.c` is ARX-only with no secret-indexed tables and 20 fixed rounds.
  `poly1305.c:105-129` branches only on buffer/`used` counts, which are message
  lengths; final reduction (`poly1305.c:145-200`) is branchless arithmetic.
- `table/chacha_fns.c:109-125` verifies with `cc_cmp_safe`.
- **Verdict: constant-time by construction**, including the tag check.

## CCM

- Tag comparison uses `cc_cmp_safe` (`ccm.c:182`) and returns one failure
  without revealing the matched prefix. Block work is AES.
- **Verdict: comparison constant-time; overall variable-time through AES.**

## CMAC

- `cmac.c:42` branches on `in[0] & 0x80` inside `dbl`; `in` is `AES_K(0)` or
  `K1`, i.e. key-derived, so this is a branch on key material (one bit of a
  derived subkey per call). The rest is AES.
- **Verdict: variable-time: key-dependent branch plus AES tables.** Low
  practical signal, but not constant-time by construction.

## HKDF and PBKDF2

- `hkdf.c:20` branches on public `salt_len`; extract/expand loop on requested
  output length. `pbkdf2.c:39-96` branches on `iterations`, `dk_len`,
  `salt_len` and block count, all public. Password/key bytes only enter HMAC.
- **Verdict: constant-time by construction** (inherit HMAC/SHA-2). PBKDF2's
  iteration count is a deliberate, public cost factor.

## DES / 3DES

- `des.c:137` reads `SBOX[i][row * 16 + col]` where the six-bit input is
  `r ^ subkey`; for decryption that is ciphertext ^ subkey. The S-box index is
  secret-dependent. `ccdes_init` branches only on `key_len` (`des.c:181`);
  permutations use fixed position-indexed tables.
- Risk: the same cache-timing class as AES, on a legacy cipher.
- **Verdict: variable-time: secret-indexed S-box.** No table-free path.

## RSA PKCS#1 v1.5 verify

- Only public-key verification exists. `rsa.c:129` uses `memcmp(sig,
  modulus)`, both public. `bn.c` branches on operand values (`bn_cmp` at
  `bn.c:14`, reduction at `bn.c:51`) and follows the exponent bits, but every
  operand (signature, modulus, public exponent) is public in verify.
- The recovered `EM` is compared with `cc_cmp_safe` (`rsa.c:151`).
- **Verdict: variable-time arithmetic on public values only; secret
  comparison constant-time.** Private-key operations must not reuse `bn.c`
  unchanged.

## X25519

- `curve25519.c:370-399` runs exactly 255 ladder iterations; the scalar bit
  selects `fe_cswap` (`curve25519.c:339-345`), which uses an all-ones/all-zero
  mask, never a branch. Inversion uses fixed addition chains
  (`curve25519.c:302-332`).
- **Verdict: constant-time by construction.** Branchless C is not a proof;
  dudect is still needed.

## Ed25519

- Signing's fixed-base and verification's double-scalar multiplication use
  `ge_cmov` (`ed25519_field.c:408-413`) over fixed bit counts (`:544-548`,
  `:582-607`). Scalar reduction subtracts with borrows, no branch (`:596`).
- The canonical-scalar check `if (limb != SC_L[j])` (`:680`) examines the
  signature scalar `s`, which is public in verification.
- **Verdict: constant-time by construction for the secret scalar and signing
  path**; the verify-only branch is on public data. Not dudect-measured.

## DER

- `der.c:19-212` branches on tags, length bytes, leading `0x00`/`0xff` and
  content values (`der.c:145-188` normalises integers by scanning content).
- This is correct for certificates and public keys, but the parser is
  **variable-time on the parsed bytes** and must not parse secret key material
  without a separate audit.
- **Verdict: variable-time: length- and value-dependent control flow.**

## RNG / HMAC-DRBG

- `rand/rng.c:22` branches on the public `system_seeded` flag.
  `drbg_hmac.c:130-162` branches on lengths, reseed counter and output block
  count, all public; HMAC does the work.
- `ccrng_uniform` retries until a draw is below `bound` (`rng.c:82-96`); the
  iteration count depends on random values, not key material. It is a
  deliberate rejection loop, not a fixed-time path.
- **Verdict: DRBG constant-time by construction; `ccrng_uniform`
  variable-time: rejection-loop iteration count.**

## Constant-time helpers

- `cc_cmp_safe` (`misc/cc_misc.c:19-27`) reads through `volatile`, ORs every
  byte difference and returns a mask-derived result; `cc_clear` writes through
  `volatile` (`:10-17`). Both are constant-time at source level, but no build
  flag stops a compiler from re-introducing a branch.

## Dudect status and measurement plan

**Status: no dudect measurement exists.** dudect is not vendored and no
harness is provided; nothing below has been run and no numbers are reported.

1. Vendor dudect as a test-only tool (not linked into the kernel), pinned
   x86-64 host, `-O2`, turbo and frequency scaling off.
2. Measure these entry points. Class A is random, class B fixed; key fixed for
   data paths, input fixed for key paths:
   - `ccaes_encrypt_block`/`ccaes_decrypt_block`, AES-128 and AES-256:
     random vs fixed plaintext, then random vs fixed key to cover
     `ccaes_expand_key`.
   - AES-GCM, CCM, XTS and CTS3 one-shots: random vs fixed plaintext.
   - `ccchacha20poly1305_*`, `ccghash_block`, `ccx25519`, Ed25519 sign:
     random vs fixed input/scalar.
   - `cchmac`, `cccmac_one_shot`, `ccpbkdf2`, `cchkdf`, `ccder_decode_*`,
     `ccrng_uniform`: random vs fixed input; for verification paths, valid vs
     invalid tag/message.
3. Collect at least 100,000 traces per class for a smoke run and 1,000,000 per
   class for a decision; apply dudect's default t-test, report the t-statistic
   and treat a persistent |t| above the 99.999% threshold as a leak until
   explained.
4. Record results per entry point in this file. Until then the "constant-time
   by construction" verdicts are source claims only; AES, DES and CMAC are
   known variable-time.
