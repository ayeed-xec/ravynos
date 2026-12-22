<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# dyld: sandbox_check

The private query dyld makes before opening a file or issuing a syscall on
behalf of a process: does the file system sandbox block it? ravynOS has no
sandbox subsystem, so nothing is blocked.

## Sources

| ID | Source | What it gives |
| --- | --- | --- |
| D1 | `Libraries/dyld/dyld/DyldDelegates.cpp:57` | the `<sandbox/private.h>` include |
| D2 | `Libraries/dyld/dyld/DyldDelegates.cpp:990-1030` | the call sites: `sandbox_check(pid, kind, filter, path)` tested with `> 0`, and the filter built as `(sandbox_filter_type)(SANDBOX_FILTER_PATH \| SANDBOX_CHECK_NO_REPORT)` and `SANDBOX_FILTER_SYSCALL_NUMBER` |
| D3 | `Libraries/dyld/dyld/DyldDelegates.cpp:685, 707` | dyld reports an error when the result says the sandbox blocked the open |

Apple's `sandbox/private.h` is not published, so the filter values
(`SANDBOX_FILTER_PATH` = 1, `SANDBOX_FILTER_SYSCALL_NUMBER` = 10,
`SANDBOX_CHECK_NO_REPORT` = 1<<8) are ravynOS's own and have no ABI weight
here: the implementation ignores the filter.

## Behavior

`sandbox_check(pid, operation, type, ...)` returns a positive number when the
sandbox blocks the operation and zero (or a negative value) when it allows it
(D2). ravynOS has no sandbox syscalls and no policy store, so a check cannot
block anything: `sandbox_check` reads and returns 0. The extra arguments the
`SANDBOX_FILTER_PATH` and `SANDBOX_FILTER_SYSCALL_NUMBER` filters pass are not
read.

## State and formats

```c
enum sandbox_filter_type {
    SANDBOX_FILTER_NONE = 0,
    SANDBOX_FILTER_PATH = 1,
    SANDBOX_FILTER_SYSCALL_NUMBER = 10,
};
#define SANDBOX_CHECK_NO_REPORT (1 << 8)
int sandbox_check(int pid, const char *operation, enum sandbox_filter_type type, ...);
```

## Tests

- dyld compiles `dyld/DyldDelegates.cpp` against `<sandbox/private.h>`.
- A build of dyld resolves `_sandbox_check` from `libsystem_sandbox.a` with no
  known gap.

## Open points

- When ravynOS gains a sandbox, this returns that service's answer instead of
  always allowing.
- Apple's libsystem_sandbox is not open source; the header is a clean-room
  model of the calls dyld makes.
