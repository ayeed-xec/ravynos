<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: mmap and munmap

Mapping memory and files. In the T1 program, dyld maps every library it loads from disk
(SYSTEM-DESIGN S14 stage a: no shared cache) and the allocator takes anonymous memory
(S13). The kernel side is XNU's BSD and VM layers (S05); the wrappers are
`libsystem_kernel` (S13), whose `mmap` checks arguments before the kernel does.

Claims marked `pending-probe` wait for request R7 in
[REQUESTS.md](../../../Tests/probes/REQUESTS.md). Each names the line of
[`syscall/mmap`](../../../Tests/probes/syscall/mmap/main.c) that settles it.

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0).

| Id | Source |
|---|---|
| S1 | `bsd/kern/syscalls.master:131,293` (`munmap` 73, `mmap` 197) |
| S2 | `bsd/sys/mman.h:110-178` (`MAP_*` values, `MAP_FAILED`) |
| S3 | `libsyscall/wrappers/unix03/mmap.c:43-63` (libc refuses length 0 and flags with neither `MAP_PRIVATE` nor `MAP_SHARED`, then adds `MAP_UNIX03`) |
| D1 | `bsd/man/man2/mmap.2` (Apple's manual page, in the XNU tree) |
| D2 | `bsd/man/man2/munmap.2` |
| O | none yet: probe [`syscall/mmap`](../../../Tests/probes/syscall/mmap/main.c) |

## Behavior

1. `mmap` is BSD call 197 (address, length, protection, flags, descriptor, offset) and
   `munmap` call 73. (S1)
2. `MAP_SHARED` is 0x1, `MAP_PRIVATE` 0x2, `MAP_FIXED` 0x10, `MAP_ANON` 0x1000, and a
   failed `mmap` returns `MAP_FAILED`, `(void *)-1`. (S2)
3. The page size is 16384 for arm64 processes and 4096 for x86_64 processes.
   (pending-probe `page-size`)
4. An anonymous private mapping is page-aligned and zero-filled. (D1; pending-probe
   `anon`)
5. Through libc, a length of 0 and flags with neither `MAP_PRIVATE` nor `MAP_SHARED`
   fail with `EINVAL` before the kernel is entered. (S3, D1; pending-probe `len-0`,
   `neither-private-nor-shared`)
6. A file mapping with an invalid descriptor fails with `EBADF`; an offset that is not
   a multiple of the page size fails with `EINVAL`. (D1; pending-probe `file-bad-fd`,
   `unaligned-offset`)
7. A private file mapping shows the file's bytes, zero beyond the end of the file up to
   the page end, and writes to it do not reach the file. (D1; pending-probe
   `file-private`, `file-private-write`)
8. Writes to a shared file mapping reach the file. (D1; pending-probe
   `file-shared-write`)
9. A shared writable mapping of a descriptor open read-only fails with `EACCES`; a
   private writable mapping of the same descriptor succeeds. (D1; pending-probe
   `shared-write-on-rdonly-fd`, `private-write-on-rdonly-fd`)
10. `munmap` of an address that is not page-aligned fails with `EINVAL`; of a mapped
    page it succeeds. (D2; pending-probe `munmap-unaligned`, `munmap`)
11. `MAP_FIXED` at a free, page-aligned address maps exactly there. (D1; pending-probe
    `fixed`)

## State and formats

None.

## Tests

`Tests/probes/syscall/mmap` becomes a ravynOS test asserting each line as observed for
the architecture it runs on.

## Open points

- dyld maps segments with `MAP_FIXED` over a reserved range and with execute
  permission; code-signing policy for executable mappings belongs to S12 and S14 and is
  not probed here.
- Claim 3 for x86_64 needs a run with `translated=0`. A run under Rosetta records the
  page size an x86_64 process sees there, which does not settle the claim.
