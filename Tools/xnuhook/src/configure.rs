// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Configure's own steps (WP1.5): the `unifdef` copies and the attribute
//! expansion `makedefs/MakeInc.rule` writes into the export and install
//! trees (`SFPINCFRAME_UNIFDEF`, `MakeInc.rule:305-309`).
//!
//! Not planned yet: `plan` writes no edge, and it plans nothing when the
//! request names no `unifdef`.

use super::Generate;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target, tools);
    Ok(Vec::new())
}
