// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The system-call generators (GAP-41): `bsd/kern/makesyscalls.sh` rewritten,
//! which writes `bsd/sys/syscall.h`, `sysproto.h`, `syscalls.c`,
//! `init_sysent.c` and the rest of `EXPORT_MI_GEN_LIST` from
//! `bsd/sys/`'s master file.
//!
//! Not planned yet: `plan` writes no edge, so `bsd/sys` cannot export the
//! generated headers the kernel includes.

use super::Generate;
use std::path::{Path, PathBuf};

pub fn plan(src: &Path, out: &Path, target: &str, hook: &Path) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target, hook);
    Ok(Vec::new())
}
