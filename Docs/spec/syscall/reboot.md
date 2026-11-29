<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# System calls: reboot

The call T0 and T1 end with: `reboot(RB_HALT)` from PID 1 halts the machine, which ends
the QEMU run (SYSTEM-DESIGN 5.2). The kernel side is XNU's BSD layer (S05); the libc
wrapper is `libsystem_kernel` (S13).

Claims marked `pending-probe` wait for request R3 in
[REQUESTS.md](../../../Tests/probes/REQUESTS.md).

## Sources

XNU paths are in `Kernel/xnu`, Apple's open-source XNU at tag `xnu-12377.121.6`
(APSL-2.0).

| Id | Source |
|---|---|
| S1 | `bsd/kern/syscalls.master:109` (`reboot` is call 55: `int opt`, `char *msg`) |
| S2 | `bsd/kern/kern_xxx.c:105-125` (the caller must be the super-user) |
| S3 | `bsd/kern/kern_prot.c:1530-1540` (`suser` fails with `EPERM` for a non-zero uid) |
| S4 | `bsd/sys/reboot.h:82` (`RB_HALT` is 0x08) |
| S5 | `libsyscall/wrappers/reboot.c:26-33` (libc `reboot(int)` passes a null message) |
| D1 | `bsd/man/man2/reboot.2` (Apple's manual page, in the XNU tree) |
| O | none yet: probe [`syscall/reboot`](../../../Tests/probes/syscall/reboot/main.c) |

## Behavior

1. `reboot` is BSD call 55 with two arguments, the option bits and a message pointer;
   libc's one-argument `reboot` passes a null message. (S1, S5)
2. `RB_HALT` is 0x08. (S4)
3. A caller whose effective uid is not 0 gets `EPERM` and nothing happens, on a release
   kernel. (S2, S3, D1; pending-probe `syscall/reboot:halt-as-user`)
4. From the super-user, `RB_HALT` halts the machine without rebooting and the call does
   not return. (D1, S2) This is not probed on a Mac: it would halt the machine running
   the probe. T0 checks it on ravynOS on every run, because the QEMU run ends only if
   the halt happens.

## State and formats

None.

## Tests

`Tests/probes/syscall/reboot` becomes a ravynOS test asserting `halt-as-user carry=1
value=1`. The T0 and T1 runs cover claim 4.

## Open points

- Claim 4 on macOS could be observed in a macOS virtual machine on Apple hardware; no
  tier needs more than T0 already shows.
