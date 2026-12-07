// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Where the stage-1 tools live, resolved the way `rv` resolves them, so the
//! integration tests pass on a clean shell: `rv bootstrap buildtools` writes
//! them under `build/toolchain/<build>-<hash>/bin`, and nothing on a fresh
//! shell puts that directory on PATH.

use std::path::{Path, PathBuf};

pub fn root() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../..")
}

/// The newest `build/toolchain/*/bin` under `tree` — the same rule as
/// `Tools/rv/src/bootstrap.rs:18`. "Newest" rather than "only", because a
/// tree can hold the output of more than one bootstrap run.
pub fn buildtools_bin(tree: &Path) -> Option<PathBuf> {
    let tools = tree.join("build").join("toolchain");
    let mut best: Option<(std::time::SystemTime, PathBuf)> = None;
    for entry in std::fs::read_dir(&tools).ok()?.flatten() {
        let bin = entry.path().join("bin");
        if !bin.is_dir() {
            continue;
        }
        let when = entry
            .metadata()
            .and_then(|m| m.modified())
            .unwrap_or(std::time::SystemTime::UNIX_EPOCH);
        if best.as_ref().is_none_or(|(t, _)| when > *t) {
            best = Some((when, bin));
        }
    }
    best.map(|(_, bin)| bin)
}

fn on_path(name: &str) -> Option<PathBuf> {
    std::env::var_os("PATH").and_then(|paths| {
        std::env::split_paths(&paths)
            .map(|dir| dir.join(name))
            .find(|p| p.is_file())
    })
}

fn in_buildtools(tree: &Path, name: &str) -> Option<PathBuf> {
    buildtools_bin(tree)
        .map(|bin| bin.join(name))
        .filter(|p| p.is_file())
}

/// A tool by name, resolved from the environment variable `var` (an explicit
/// path wins), then PATH, then the bootstrapped bin. The error names all three
/// so a red run says what to do rather than only what was missing.
pub fn tool(tree: &Path, name: &str, var: &str) -> Result<PathBuf, String> {
    if let Some(path) = std::env::var_os(var) {
        return Ok(PathBuf::from(path));
    }
    on_path(name)
        .or_else(|| in_buildtools(tree, name))
        .ok_or_else(|| {
            format!(
                "{name} not found: set {var}, put it on PATH, or build the \
                 stage-1 tools with `rv bootstrap buildtools`"
            )
        })
}

/// `tool`, with the error text as the panic message.
pub fn tool_or_panic(tree: &Path, name: &str, var: &str) -> PathBuf {
    tool(tree, name, var).unwrap_or_else(|e| panic!("{e}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A tree with two bootstrap runs, the second newer and the only one that
    /// has the tool. Independent of PATH, so the assertion is about the rule.
    fn fake_tree(name: &str) -> PathBuf {
        let dir =
            Path::new(env!("CARGO_TARGET_TMPDIR")).join(format!("{name}-{}", std::process::id()));
        let old = dir.join("build/toolchain/buildtools-old/bin");
        let new = dir.join("build/toolchain/buildtools-new/bin");
        std::fs::create_dir_all(&old).unwrap();
        std::fs::write(old.join("stale"), b"").unwrap();
        std::thread::sleep(std::time::Duration::from_millis(10));
        std::fs::create_dir_all(&new).unwrap();
        std::fs::write(new.join("unifdef"), b"").unwrap();
        dir
    }

    #[test]
    fn the_newest_bootstrap_bin_is_the_one_used() {
        let dir = fake_tree("buildtools-newest");
        assert_eq!(
            buildtools_bin(&dir),
            Some(dir.join("build/toolchain/buildtools-new/bin"))
        );
        assert_eq!(
            in_buildtools(&dir, "unifdef"),
            Some(dir.join("build/toolchain/buildtools-new/bin/unifdef"))
        );
        assert_eq!(in_buildtools(&dir, "stale"), None);
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn a_missing_tool_names_the_three_places_it_looked() {
        let dir = fake_tree("buildtools-missing");
        let err = tool(&dir, "no-such-stage-1-tool", "NO_SUCH_VAR").unwrap_err();
        for want in [
            "no-such-stage-1-tool",
            "NO_SUCH_VAR",
            "rv bootstrap buildtools",
        ] {
            assert!(err.contains(want), "{err} must name {want}");
        }
        std::fs::remove_dir_all(&dir).unwrap();
    }
}
