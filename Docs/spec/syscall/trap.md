<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: the raw trap convention

How a program enters a BSD system call without `libsystem_kernel`, and how the kernel
reports success and failure. The freestanding T0 program makes every call this way
(SYSTEM-DESIGN 5.2), and `libsystem_kernel`'s stubs rely on the same convention (S13).
The kernel side is XNU's BSD layer (S05); the stubs are `Kernel/xnu/libsyscall` (S13).

Claims marked `pending-probe` come from the sources below and wait for the probe run
named next to them ([REQUESTS.md](../../../Tests/probes/REQUESTS.md), request R1).

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0, `VENDORS`).

| Id | Source |
|---|---|
| S1 | `osfmk/mach/i386/syscall_sw.h:135-137,149,158-160` (call classes, number mask) |
| S2 | `bsd/dev/i386/systemcalls.c:309-310,412-439` (x86_64 dispatch and return) |
| S3 | `bsd/dev/arm/systemcalls.c:103,112,468-483,503-531` (arm64 dispatch and return) |
| S4 | `libsyscall/custom/SYS.h:130-132` (x86_64 stub: fourth argument in `r10`) |
| S5 | `bsd/kern/subr_xxx.c:181-186`, `bsd/sys/signalvar.h:179-185` (`nosys`) |
| S6 | `bsd/kern/syscalls.master` (numbers: `write` 4, line 49; `pipe` 42, line 96; `pread` 153, line 237) |
| O | none yet: probe [`syscall/trap`](../../../Tests/probes/syscall/trap/main.c) |

## Behavior

1. On x86_64 a BSD call is the `syscall` instruction with `rax` holding
   `0x2000000 | n`: the call class sits in bits 24-31 and class 2 is BSD. (S1, S2;
   pending-probe `syscall/trap:write-ok`)
2. On x86_64 the arguments are in `rdi`, `rsi`, `rdx`, `r10`, `r8`, `r9`; the stub
   moves the fourth argument from `rcx` to `r10` because `syscall` overwrites `rcx`.
   (S4; pending-probe `syscall/trap:pread-4-args`, `pread-4-args-bytes` for the first
   four)
3. On arm64 a BSD call is `svc #0x80` with `n` in `x16` and the arguments in `x0`
   upward. (S3; pending-probe `syscall/trap:write-ok`, `syscall/trap:pread-4-args`,
   `pread-4-args-bytes`)
4. On success the carry flag is clear and the result is in `rax` (`x0`); a second
   result, where a call has one, is in `rdx` (`x1`): `pipe` returns its read end in
   the first and its write end in the second. (S2, S3, S6; pending-probe
   [`syscall/trap:write-ok`](../../../Tests/probes/syscall/trap/main.c),
   `write-ok-bytes`, `pipe-two-results`, `pipe-two-results-connected`)
5. On failure the carry flag is set and `rax` (`x0`) holds the errno value as a
   positive number, not negated; on arm64 `x1` is set to 0, where it held the second
   argument before the call. For `write` on fd -1 the value is `EBADF` (9); for a
   buffer at an unmapped address it is `EFAULT` (14). (S2, S3, S6; pending-probe
   `syscall/trap:write-ebadf`, `syscall/trap:write-efault`, the `second=` field on
   arm64)
6. A number past the end of the call table runs `nosys`, which posts `SIGSYS` to the
   calling thread and fails with `ENOSYS` (78). Release kernels always post the signal;
   only DEVELOPMENT and DEBUG kernels can turn it off with the `-no_sigsys` boot-arg.
   (S5; pending-probe `syscall/trap:absent`, `syscall/trap:absent-sigsys`)
7. A process may make these traps from its own code, not only from
   `libsystem_kernel`. (pending-probe `syscall/trap:write-ok`)

## State and formats

None beyond the registers above.

## Tests

`Tests/probes/syscall/trap` runs on ravynOS as a test once the early-tier harness can
run a dynamic program (S13 stage a). It will assert the lines the macOS run shows. If
the run confirms the claims above, those are `write-ok carry=0 value=2`, `pread-4-args
carry=0 value=2` with `match=1`, `pipe-two-results carry=0` with `match=1`,
`write-ebadf carry=1 value=9` and `write-efault carry=1 value=14` (each with `second=0`
on arm64), and `absent carry=1 value=78` with one `SIGSYS`. T0 exercises claims 1, 3
and 5 and the first half of claim 4 on every boot.

## Open points

- x86_64 claims need a run with `translated=0` (an Intel Mac); a run under Rosetta
  shows what Rosetta emulates, which is recorded but does not settle them.
- Mach traps (negative numbers on arm64, class 1 on x86_64) are not covered; T0 makes
  none.
- Two arm64 details in S3 are not probed because neither T0 nor `libsystem_kernel`'s
  ordinary stubs use them: when `x16` is 0 the kernel takes the number from `x0` (the
  indirect `syscall(2)` form), and it truncates the number to 16 bits. How the x86_64
  kernel treats bits outside the class and number fields (S1, S2) is likewise not
  probed.
- Arguments past the fourth (`r8`, `r9`; `x4` upward) are not probed; T0 makes no
  call with more than three.
- What `rdx` holds after a failed call on x86_64 is not claimed: S2 leaves it as it
  was, and no caller reads it.
