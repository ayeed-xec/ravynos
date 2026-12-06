// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Compile edges (WP1.5): XNU's sources, its include roots and the flags
//! `makedefs/MakeInc.cmd` gives each file. The hook plans the object at
//! `<out>/obj/<source relative to out>.o` (S01), which is what `link`
//! inputs name.
//!
//! Not planned yet: `plan` writes no edge, and it plans nothing when the
//! request names no `cc`.

use super::Compile;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Compile>, String> {
    let _ = (src, out, target, tools);
    Ok(Vec::new())
}
