<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# dyld: amfi_check_dyld_policy_self

How dyld learns which library-loading policies the platform allows, and what
ravynOS's replacement for Apple's AMFI answers. dyld calls the query when it is
built with `BUILDING_DYLD` and is not on a simulator; ravynOS has no AMFI
service, so the answer allows every policy.

## Sources

| ID | Source | What it gives |
| --- | --- | --- |
| D1 | `Libraries/dyld/dyld/DyldDelegates.cpp:84-98, 200-219` | input/output flag names, the `extern "C"` prototype, and the call contract: a nonzero return means no flags |
| D2 | `Libraries/dyld/dyld/DyldProcessConfig.cpp:67-84, 893-903` | the two extra output flags dyld-1378 tests, and every flag's use |
| D3 | `Libraries/dyld/dyld/DyldProcessConfig.cpp:63-65`, `DyldDelegates.cpp:75-77`, `dyldMain.cpp:61`, `DyldRuntimeState.cpp:53` | the `<libamfi.h>` include and the compile guards that need it |

D1 gives the output flag values 1<<0 to 1<<7. D2 gives 1<<8 and 1<<9. D1
gives `AMFI_DYLD_INPUT_PROC_IN_SIMULATOR` = 1<<0; the other two input flags
(1<<1, 1<<2) are inferred from their order in D1's call site and are unused by
ravynOS's implementation.

## Behavior

`amfi_check_dyld_policy_self(input_flags, output_flags)` returns 0 on success
and stores a mask of `AMFI_DYLD_OUTPUT_*` flags in `*output_flags`; a nonzero
return makes dyld use zero flags (D1). ravynOS has no AMFI policy service and
no restriction on where libraries may be loaded from, so the ravynOS
implementation returns 0 and stores every `ALLOW_*` bit:

- at-path libraries, `DYLD_LIBRARY_PATH`-style variables, custom shared cache,
  classic fallback paths, `DYLD_PRINT_*`, failed library insertion, library
  interposing, embedded env vars, development env vars and libSystem
  overrides are all allowed (D2 names each flag).

`input_flags` is ignored. `output_flags` may be null; nothing is written then.

## State and formats

```c
int amfi_check_dyld_policy_self(uint64_t input_flags, uint64_t *output_flags);
```

Output flags are `1 << 0` through `1 << 9` as listed in
`Libraries/libamfi/include/libamfi.h`.

## Tests

- dyld and libdyld compile against `<libamfi.h>`.
- A build of dyld resolves `_amfi_check_dyld_policy_self` from `libamfi.a`
  with no known gap.

## Open points

- When ravynOS gains a code-signing or policy service, this implementation
  should consult it instead of allowing every policy.
- The values of the two input flags 1<<1 and 1<<2 are inferred (no published
  header is in the pinned trees).
- Apple's libamfi is not open source; this is a clean-room model of the
  contract dyld relies on.
