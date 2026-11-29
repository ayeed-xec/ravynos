<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: read and write

Transferring bytes through a descriptor. T0 writes its report to `/dev/console`
(SYSTEM-DESIGN 5.2); T1 prints through `stdout` and `NSLog`, and its `NSData` checks
read and write files (S15); dyld reads the headers of every library it loads (S14).
The kernel side is XNU's BSD and VFS layers (S05); the wrappers are `libsystem_kernel`
(S13).

Claims marked `pending-probe` wait for request R5 in
[REQUESTS.md](../../../Tests/probes/REQUESTS.md). Each names the line of
[`syscall/read-write`](../../../Tests/probes/syscall/read-write/main.c) that settles it.

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0).

| Id | Source |
|---|---|
| S1 | `bsd/kern/syscalls.master:48-49` (`read` is call 3, `write` call 4; both return `user_ssize_t`) |
| D1 | `bsd/man/man2/read.2` (Apple's manual page, in the XNU tree) |
| D2 | `bsd/man/man2/write.2` |
| D3 | `bsd/man/man2/open.2` (`O_APPEND`) |
| O | none yet: probe [`syscall/read-write`](../../../Tests/probes/syscall/read-write/main.c) |

## Behavior

1. `read` is BSD call 3 and `write` call 4, each taking a descriptor, a buffer and a
   count and returning a byte count. (S1)
2. `write` of n bytes to a regular file returns n; a count of 0 returns 0. (D2;
   pending-probe `write-5`, `write-0`)
3. `read` returns the bytes available when fewer than asked remain, then 0 at end of
   file; a count of 0 returns 0. (D1; pending-probe `read-short`, `read-at-eof`,
   `read-0`)
4. A buffer at an unmapped address fails with `EFAULT`, for both directions. (D1, D2;
   pending-probe `write-efault`, `read-efault`)
5. `write` on a descriptor opened read-only, and `read` on one opened write-only, fail
   with `EBADF`; so do both on a descriptor that is not open. (D1, D2; pending-probe
   `write-on-rdonly`, `read-on-wronly`, `read-minus-1`, `write-closed`)
6. With `O_APPEND` every write goes to the end of the file, whatever the offset was,
   and leaves the offset there. (D3; pending-probe `append`)
7. `read` on a directory descriptor fails with `EISDIR`. (D1; pending-probe
   `read-on-dir`)

## State and formats

None.

## Tests

`Tests/probes/syscall/read-write` becomes a ravynOS test asserting each line as
observed. T0 exercises `write` to `/dev/console` on every boot.

## Open points

- Writes to a terminal or the console (partial writes, `O_NONBLOCK`) are not probed;
  T0 writes short lines to a console that accepts them whole.
