// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `version.c` and the kernel's export lists and symbol sets (WP1.5).
//!
//! Not planned yet: `plan` writes no edge.

use super::Generate;
use std::path::{Path, PathBuf};

pub fn plan(src: &Path, out: &Path, target: &str) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target);
    Ok(Vec::new())
}
