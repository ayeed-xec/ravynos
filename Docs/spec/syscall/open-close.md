<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: open and close

Opening and closing files and directories. T0 opens `/dev/console` (SYSTEM-DESIGN 5.2);
the T1 program's `NSData` and `NSFileManager` checks open, create and close files and
directories under `/tmp` (S15), and dyld opens every library it loads (S14 stage a).
The kernel side is XNU's BSD and VFS layers (S05); the wrappers are `libsystem_kernel`
(S13).

Claims marked `pending-probe` wait for request R4 in
[REQUESTS.md](../../../Tests/probes/REQUESTS.md). Each names the line of
[`syscall/open-close`](../../../Tests/probes/syscall/open-close/main.c) that settles it.

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0).

| Id | Source |
|---|---|
| S1 | `bsd/kern/syscalls.master:50-51` (`open` is call 5, `close` call 6) |
| S2 | `bsd/sys/fcntl.h:98-171` (`O_*` values) |
| D1 | `bsd/man/man2/open.2` (Apple's manual page, in the XNU tree) |
| D2 | `bsd/man/man2/close.2` |
| O | none yet: probe [`syscall/open-close`](../../../Tests/probes/syscall/open-close/main.c) |

## Behavior

1. `open` is BSD call 5 (path, flags, mode) and `close` is call 6 (descriptor). (S1)
2. Flag values: `O_RDONLY` 0, `O_WRONLY` 1, `O_RDWR` 2, `O_APPEND` 0x8, `O_CREAT`
   0x200, `O_TRUNC` 0x400, `O_EXCL` 0x800, `O_NOCTTY` 0x20000, `O_DIRECTORY`
   0x100000, `O_CLOEXEC` 0x1000000. (S2)
3. `open` returns the lowest descriptor not in use. (pending-probe `lowest-free`)
4. A file created by `open` gets the requested mode with the process umask cleared from
   it: mode 0666 under umask 022 gives 0644. (D1; pending-probe `create-mode`)
5. A missing file without `O_CREAT` fails with `ENOENT`, and so does the empty path.
   (D1; pending-probe `missing`, `empty-path`)
6. `O_CREAT | O_EXCL` on an existing file fails with `EEXIST`. (D1; pending-probe
   `excl-exists`)
7. A regular file used as a directory in the path fails with `ENOTDIR`; so does
   `O_DIRECTORY` on a regular file. (D1; pending-probe `file-as-dir-component`,
   `o-directory-on-file`)
8. A directory opened for writing (`O_WRONLY` or `O_RDWR`) fails with `EISDIR`; opened
   `O_RDONLY` it succeeds. (D1; pending-probe `dir-wronly`, `dir-rdwr`, `dir-rdonly`)
9. A path component longer than 255 bytes fails with `ENAMETOOLONG`. (D1;
   pending-probe `name-256`)
10. `O_TRUNC` on an existing file opened for writing sets its size to 0. (D1;
    pending-probe `trunc`)
11. `O_CLOEXEC` sets `FD_CLOEXEC` on the new descriptor. (D1; pending-probe `cloexec`)
12. `close` of an open descriptor returns 0; a second `close` of it, or `close(-1)`,
    fails with `EBADF`. (D2; pending-probe `close-once`, `close-again`,
    `close-minus-1`)
13. `/dev/console` is a character device. Its mode, owner and what an ordinary user
    gets on opening it for writing are recorded by the probe; T0 opens it as root,
    which the probe does not do. (pending-probe `console-node`, `console-open-user`)

## State and formats

Descriptors index the per-process file table; `FD_CLOEXEC` is a per-descriptor flag,
not a file flag.

## Tests

`Tests/probes/syscall/open-close` becomes a ravynOS test asserting each line as
observed. T0 exercises `open` of `/dev/console` on every boot.

## Open points

- Answers can depend on the file system: the probe records nothing about it, because
  none of these cases differ between APFS and HFS+ by their documentation. A run with
  `--workdir` on an HFS+ volume (the T1 root) would settle that.
