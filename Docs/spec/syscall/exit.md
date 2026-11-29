<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: exit and the status a parent sees

What a parent reads from `wait4` for each value a child passes to `exit`. The T1
program reports its result through its exit status: it "exits 0 only if all pass"
(SYSTEM-DESIGN S15). T0 is different: it runs as PID 1, prints its verdict and halts
with `reboot(RB_HALT)` (5.2), so it does not exit, although 5.1 says T0 "reports its
exit status" and the S06 and S07 boot tests look for a printed "T0 exit status". This
spec covers `exit` as T1 and later programs use it; how T0's status reaches the serial
log is the early-tier harness's question (WP1.12), not this spec's. The kernel side is
XNU's BSD layer (S05); the libc `_exit` wrapper is `libsystem_kernel` (S13).

Claims marked `pending-probe` wait for request R2 in
[REQUESTS.md](../../../Tests/probes/REQUESTS.md).

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0).

| Id | Source |
|---|---|
| S1 | `bsd/kern/syscalls.master:46` (`exit` is call 1, takes one `int`) |
| S2 | `bsd/kern/kern_exit.c:1606-1609` (`exit` keeps the top byte aside and builds the status with `W_EXITCODE`), `:1753` (`p_xstat`) |
| S3 | `bsd/kern/kern_exit.c:3110-3116` (`wait4` copies out `p_xstat & 0xffff`) |
| S4 | `bsd/sys/wait.h:144,158` (`WEXITSTATUS`, `W_EXITCODE`) |
| D1 | `bsd/man/man2/_exit.2` (Apple's manual page, in the XNU tree) |
| O | none yet: probe [`syscall/exit`](../../../Tests/probes/syscall/exit/main.c) |

## Behavior

1. `exit` is BSD call 1 with the status as its only argument, and does not return.
   (S1, D1; pending-probe `syscall/exit:trap-0`, `syscall/exit:trap-42`: a
   `trap-returned=1` line would show the trap returned)
2. The kernel stores the status as `value << 8` with signal number 0, so a normal exit
   reads back with `WIFEXITED` true and `WEXITSTATUS` equal to the value's low 8 bits.
   (S2, S4; pending-probe `syscall/exit:libc-42`, `syscall/exit:trap-42`)
3. `wait4` hands the parent only the low 16 bits of the stored status, so a value with
   bits above the low byte reads back as its low byte: 256 reads as 0, 0x1234 as 0x34,
   -1 as 255, and the `status` word itself is `(value & 0xff) << 8`. (S2, S3; pending-probe
   `syscall/exit:libc-256`, `syscall/exit:trap-0x1234`, `syscall/exit:libc-minus-1`,
   `syscall/exit:trap-minus-1`)
4. The libc `_exit` and the raw trap give the same status for the same value.
   (pending-probe: every `libc-*` line against the `trap-*` line of the same value)

## State and formats

The status word for a normal exit is `(value & 0xff) << 8`; the low 7 bits hold the
terminating signal, 0 for a normal exit (S4).

## Tests

`Tests/probes/syscall/exit` becomes a ravynOS test asserting each line's `code=`.

## Open points

- The top byte the kernel keeps aside (`p_xhighbits`, S2) is reported elsewhere (exit
  reasons); no tier reads it.
- What happens when PID 1 exits instead of halting is not probed here: on macOS that
  needs the init process, which a probe cannot be.
