// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! mig over the kernel's `osfmk/mach/*.defs` (WP1.5). mig writes
//! `mach/*.h` and the `*_server.c` sources every osfmk source includes;
//! without them the compile stops at `<mach/task.h>`.
//!
//! Not planned yet: `plan` writes no edge, and it plans nothing when the
//! request names no `mig` (rv leaves a tool out rather than give it a path
//! that does not run).

use super::Generate;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    hook: &Path,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target, hook, tools);
    Ok(Vec::new())
}
