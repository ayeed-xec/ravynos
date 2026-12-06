// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `meta_features.h` (WP1.5): the header `xnu-config` writes
//! (`SETUP/config/mkheaders.c`) and every `libkern` source is compiled with
//! (`-include`, `libkern/conf/Makefile.template:19`).
//!
//! Not planned yet: `plan` writes no edge, so the compile step is refused
//! until this module emits one; the hook's own refusal is the record that
//! the header is missing, not a guess at its contents.

use super::Generate;
use std::path::{Path, PathBuf};

pub fn plan(src: &Path, out: &Path, target: &str) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target);
    Ok(Vec::new())
}
