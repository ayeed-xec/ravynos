// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The libsyscall generators (GAP-41): `libsyscall/xcodescripts/
//! create-syscalls.pl` and `compile-syscalls.pl` rewritten.
//!
//! Not planned yet: `plan` writes no edge.

use super::Generate;
use std::path::{Path, PathBuf};

pub fn plan(src: &Path, out: &Path, target: &str) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target);
    Ok(Vec::new())
}
