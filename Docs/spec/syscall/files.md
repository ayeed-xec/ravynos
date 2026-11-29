<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: path operations

`stat`, `mkdir`, `rmdir`, `unlink`, `rename` and directory listing: the calls under the
T1 program's `NSFileManager` methods (`fileExistsAtPath:`,
`createDirectoryAtPath:withIntermediateDirectories:attributes:error:`,
`contentsOfDirectoryAtPath:error:`, `removeItemAtPath:error:`) and `NSData
writeToFile:atomically:` (SYSTEM-DESIGN S15), on the read-write ramdisk root of the T1
image (S19). The kernel side is XNU's VFS layer and the HFS kext (S05, S19); the
wrappers are `libsystem_kernel` and Libc's `readdir` (S13).

Claims marked `pending-probe` wait for request R6 in
[REQUESTS.md](../../../Tests/probes/REQUESTS.md). Each names the line of
[`syscall/files`](../../../Tests/probes/syscall/files/main.c) that settles it.

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0).

| Id | Source |
|---|---|
| S1 | `bsd/kern/syscalls.master:55,206,220-221,519-521,525` (`unlink` 10, `rename` 128, `mkdir` 136, `rmdir` 137, `stat64` 338, `fstat64` 339, `lstat64` 340, `getdirentries64` 344) |
| D1 | `bsd/man/man2/mkdir.2` (Apple's manual page, in the XNU tree) |
| D2 | `bsd/man/man2/rmdir.2` |
| D3 | `bsd/man/man2/unlink.2` |
| D4 | `bsd/man/man2/rename.2` |
| D5 | `bsd/man/man2/stat.2` |
| D6 | `bsd/man/man2/getdirentries.2` |
| O | none yet: probe [`syscall/files`](../../../Tests/probes/syscall/files/main.c) |

## Behavior

1. Call numbers: `unlink` 10, `rename` 128, `mkdir` 136, `rmdir` 137, `stat64` 338,
   `fstat64` 339, `lstat64` 340, `getdirentries64` 344. (S1)
2. `mkdir` applies the umask to the requested mode: 0777 under umask 022 gives 0755.
   (D1; pending-probe `mkdir`, `mkdir-mode`)
3. `mkdir` of an existing name fails with `EEXIST`, whether it names a directory or a
   file, and with `ENOENT` when a parent is missing. (D1; pending-probe
   `mkdir-exists`, `mkdir-over-file`, `mkdir-missing-parent`)
4. `stat` of a regular file reports a regular file with its size and one link; of a
   missing name `ENOENT`; through a regular file used as a directory `ENOTDIR`. (D5;
   pending-probe `stat-file`, `stat-missing`, `stat-through-file`)
5. The link count of an empty directory and whether a listing includes `.` and `..`
   are recorded for the file system the run used. (D6; pending-probe
   `empty-dir-nlink`, `empty-dir-listing`, `one-file-listing`, `filesystem`)
6. Whether a name differing only in case finds the file is recorded for the file
   system the run used. S19 makes the T1 root case-insensitive HFS+. (pending-probe
   `stat-other-case`, `filesystem`)
7. `rmdir` of a directory that holds anything besides `.` and `..` fails with
   `ENOTEMPTY`; of a regular file with `ENOTDIR`; of an empty directory it succeeds.
   (D2; pending-probe `rmdir-not-empty`, `rmdir-on-file`, `rmdir`)
8. `rmdir` of a path ending in `.` is refused; the errno is recorded. (pending-probe
   `rmdir-dot`)
9. `unlink` of a directory by a non-root user fails with `EPERM`, not `EISDIR`; of a
   missing name with `ENOENT`. (D3; pending-probe `unlink-on-dir`, `unlink-missing`)
10. `rename` of a file over an existing file replaces it in one step: afterwards the
    target name holds the new content. This is what `writeToFile:atomically:` relies
    on. (D4; pending-probe `rename-over-file`, `rename-over-file-content`)
11. `rename` fails with `ENOENT` when the source is missing; with `EISDIR` for a file
    over a directory; with `ENOTDIR` for a directory over a file; with `ENOTEMPTY` for
    a directory over a non-empty directory. (D4; pending-probe `rename-missing`,
    `rename-file-over-dir`, `rename-dir-over-file`, `rename-dir-over-non-empty-dir`)

## State and formats

`struct stat` and `struct dirent` are the 64-bit-inode layouts (`stat64`,
`getdirentries64`); their field offsets are not specified here and belong to S03's
headers.

## Tests

`Tests/probes/syscall/files` becomes a ravynOS test on the T1 image's HFS+ root,
asserting each line as observed on HFS+.

## Open points

- The default run uses the Mac's APFS volume. Claims 5 and 6 depend on the file
  system; the owner's second run, with `--workdir` on a mounted HFS+ image (see
  REQUESTS.md), records them for HFS+, which is what T1 runs on.
- The libc listing reads through `getdirentries64`; that Libc's `readdir` uses it is
  taken from S1 and Libc's source, not observed.
