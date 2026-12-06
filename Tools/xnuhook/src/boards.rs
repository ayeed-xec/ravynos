// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The arm64 board and CPU defines configure derives (WP1.5).
//! `osfmk/arm64/proc_reg.h:255` stops at `#error processor not supported`
//! without them, so no arm64 kernel source compiles.
//!
//! Not planned yet: `plan` writes no edge.

use super::Generate;
use std::path::{Path, PathBuf};

pub fn plan(src: &Path, out: &Path, target: &str) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target);
    Ok(Vec::new())
}
