// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The kernel link (WP1.5, GAP-15): every object the compile step produced,
//! linked by `ld64` with no stub object standing in for a missing one. A
//! symbol the tree does not define keeps the link unplanned, so the hook
//! refuses rather than links a kernel with holes.
//!
//! Not planned yet: `plan` writes no edge, and it plans nothing when the
//! request names no `ld`.

use super::{Compile, Link};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub fn plan(
    out: &Path,
    target: &str,
    config: &str,
    compile: &[Compile],
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Link>, String> {
    let _ = (out, target, config, compile, tools);
    Ok(Vec::new())
}
