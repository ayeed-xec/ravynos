// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

// How a BSD system call made by a raw trap reports success and failure, as the
// freestanding T0 program sees it. Spec: Docs/spec/syscall/trap.md.

#include <signal.h>

#include "../../probe.h"

enum { SYS_write_ = 4, SYS_absent = 4000 };

static volatile sig_atomic_t sigsys_seen;

static void on_sigsys(int sig)
{
    (void)sig;
    sigsys_seen++;
}

int main(int argc, char **argv)
{
    probe_enter(argc, argv);

    int p[2];
    must(pipe(p) == 0, "pipe");

    // Success: the return register holds the result and the carry flag is clear.
    struct trap_result ok = unix_trap(SYS_write_, p[1], (long)"rv", 2);
    probe_trap("write-ok", ok);
    if (!ok.carry && ok.value == 2) {
        char got[2] = {0, 0};
        must(read(p[0], got, 2) == 2, "read back");
        probe_note("write-ok-bytes", "match=%d", got[0] == 'r' && got[1] == 'v');
    }

    // Failure: the carry flag is set and the return register holds errno, positive.
    probe_trap("write-ebadf", unix_trap(SYS_write_, -1, (long)"rv", 2));
    probe_trap("write-efault", unix_trap(SYS_write_, p[1], 8, 2));

    // A number past the end of the table: XNU's nosys posts SIGSYS, then fails.
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigsys;
    must(sigaction(SIGSYS, &sa, NULL) == 0, "sigaction SIGSYS");
    probe_trap("absent", unix_trap(SYS_absent, 0, 0, 0));
    probe_note("absent-sigsys", "count=%d", (int)sigsys_seen);
    return 0;
}
