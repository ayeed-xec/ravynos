// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Rust host tools (S01, S02): `kind = "host-tool"` with `cargo = "Cargo.toml"`,
//! built for target `host` with `cargo build --locked --release`.

use crate::manifest::Manifest;
use std::path::{Path, PathBuf};
use std::process::Command;

/// Builds the tool and returns its binary, which is named after the component.
/// The cargo target directory is `build/host/<name>/cargo/`, so a build never
/// writes into the crate's own `target/`. cargo runs from the tree root, so
/// the tree's `.cargo/config.toml` and `rust-toolchain.toml` apply.
pub fn cargo_build(tree: &Path, m: &Manifest) -> Result<PathBuf, String> {
    let manifest_path = tree.join(&m.dir).join(&m.cargo);
    let target_dir = tree.join("build").join("host").join(&m.name).join("cargo");
    let status = Command::new("cargo")
        .current_dir(tree)
        .args(["build", "--locked", "--release", "--manifest-path"])
        .arg(&manifest_path)
        .arg("--target-dir")
        .arg(&target_dir)
        .status()
        .map_err(|e| format!("error: {}: cannot run cargo: {e}", m.name))?;
    if !status.success() {
        return Err(format!(
            "error: {}: cargo build of {} failed with {status}",
            m.name,
            manifest_path.display()
        ));
    }
    let binary = target_dir.join("release").join(&m.name);
    if !binary.is_file() {
        return Err(format!(
            "error: {}: cargo built no binary named {} (a host tool's binary is named after its component)",
            m.name,
            binary.display()
        ));
    }
    Ok(binary)
}
