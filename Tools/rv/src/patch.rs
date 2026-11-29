// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The patched build copy of a vendored tree (S01, ADR-10). A vendored tree
//! is never edited; a component whose `source_root` points into one builds
//! from `build/<target>/<name>/src/`, a copy of the pinned tree with its
//! series applied by rvpatch. The series file lists, in apply order, patch
//! files or series directories whose `*.patch` files apply in name order
//! (S05).

use crate::vendors::Pin;
use std::path::{Path, PathBuf};
use std::process::Command;

/// Makes the copy at `dest` unless one made from the same pin and patches is
/// already there. A copy from other inputs is never overwritten: rv stops and
/// names it.
pub fn copy(tree: &Path, pin: &Pin, dest: &Path) -> Result<(), String> {
    let patches = series(tree, pin)?;
    let mut key = format!("tree {}\n", pin.tree);
    for patch in &patches {
        let bytes = std::fs::read(patch)
            .map_err(|e| format!("error: E-PATCH: read {}: {e}", patch.display()))?;
        key.push_str(&format!(
            "{:016x} {}\n",
            fnv1a(&bytes),
            display(tree, patch)
        ));
    }
    let stamp = dest.with_extension("stamp");
    if dest.exists() {
        return match std::fs::read_to_string(&stamp) {
            Ok(old) if old == key => Ok(()),
            _ => Err(format!(
                "error: E-STALE-COPY: {} was not made from the current pin and patches of {}; \
                 move it aside and build again",
                dest.display(),
                pin.path
            )),
        };
    }
    copy_tree(&tree.join(&pin.path), dest)?;
    for patch in &patches {
        let status = Command::new("rvpatch")
            .arg("-p1")
            .arg(patch)
            .current_dir(dest)
            .status()
            .map_err(|e| {
                format!("error: E-PATCH: cannot run rvpatch (stage-1 build tools, rv bootstrap buildtools): {e}")
            })?;
        if !status.success() {
            return Err(format!(
                "error: E-PATCH: {} does not apply to {} ({status})",
                display(tree, patch),
                pin.path
            ));
        }
    }
    std::fs::write(&stamp, key).map_err(|e| format!("error: write {}: {e}", stamp.display()))
}

/// The patch files the series names, in apply order.
fn series(tree: &Path, pin: &Pin) -> Result<Vec<PathBuf>, String> {
    let dir = tree.join(&pin.patches);
    let list = dir.join("series");
    let text = std::fs::read_to_string(&list)
        .map_err(|e| format!("error: E-PATCH: read {}: {e}", list.display()))?;
    let mut patches = Vec::new();
    for entry in text.lines().map(str::trim) {
        if entry.is_empty() || entry.starts_with('#') {
            continue;
        }
        let path = dir.join(entry);
        if path.is_dir() {
            let mut files: Vec<PathBuf> = std::fs::read_dir(&path)
                .map_err(|e| format!("error: E-PATCH: read {}: {e}", path.display()))?
                .flatten()
                .map(|e| e.path())
                .filter(|p| p.extension().is_some_and(|x| x == "patch"))
                .collect();
            files.sort();
            patches.extend(files);
        } else if path.is_file() {
            patches.push(path);
        } else {
            return Err(format!(
                "error: E-PATCH: {} names {entry}, which does not exist",
                list.display()
            ));
        }
    }
    Ok(patches)
}

fn copy_tree(from: &Path, to: &Path) -> Result<(), String> {
    let fail = |p: &Path, e: std::io::Error| format!("error: copy {}: {e}", p.display());
    std::fs::create_dir_all(to).map_err(|e| fail(to, e))?;
    for entry in std::fs::read_dir(from)
        .map_err(|e| fail(from, e))?
        .flatten()
    {
        let src = entry.path();
        let dst = to.join(entry.file_name());
        let kind = entry.file_type().map_err(|e| fail(&src, e))?;
        if kind.is_symlink() {
            let link = std::fs::read_link(&src).map_err(|e| fail(&src, e))?;
            std::os::unix::fs::symlink(link, &dst).map_err(|e| fail(&dst, e))?;
        } else if kind.is_dir() {
            copy_tree(&src, &dst)?;
        } else {
            std::fs::copy(&src, &dst).map_err(|e| fail(&src, e))?;
        }
    }
    Ok(())
}

/// FNV-1a: enough to tell one patch text from another in the stamp.
fn fnv1a(bytes: &[u8]) -> u64 {
    bytes.iter().fold(0xcbf2_9ce4_8422_2325, |h, b| {
        (h ^ u64::from(*b)).wrapping_mul(0x0100_0000_01b3)
    })
}

fn display(tree: &Path, path: &Path) -> String {
    path.strip_prefix(tree)
        .unwrap_or(path)
        .display()
        .to_string()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    /// A series directory applies its patches in name order, and a second
    /// build reuses the copy instead of patching it twice.
    #[test]
    fn series_directories_apply_in_name_order() {
        let root = std::env::temp_dir().join(format!("rv-patch-{}", std::process::id()));
        fs::create_dir_all(root.join("K/patches/two")).unwrap();
        fs::write(root.join("K/patches/series"), "# order\none.patch\ntwo\n").unwrap();
        fs::write(root.join("K/patches/one.patch"), "").unwrap();
        fs::write(root.join("K/patches/two/0002-b.patch"), "").unwrap();
        fs::write(root.join("K/patches/two/0001-a.patch"), "").unwrap();
        fs::write(root.join("K/patches/two/README"), "").unwrap();
        let pin = Pin {
            path: String::from("K/xnu"),
            tree: String::from("t"),
            patches: String::from("K/patches"),
        };
        let names: Vec<String> = series(&root, &pin)
            .unwrap()
            .iter()
            .map(|p| display(&root, p))
            .collect();
        assert_eq!(
            names,
            [
                "K/patches/one.patch",
                "K/patches/two/0001-a.patch",
                "K/patches/two/0002-b.patch"
            ]
        );
        fs::write(root.join("K/patches/series"), "three\n").unwrap();
        assert!(series(&root, &pin).unwrap_err().contains("names three"));
        fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn a_copy_from_other_inputs_is_not_overwritten() {
        let root = std::env::temp_dir().join(format!("rv-patch-stale-{}", std::process::id()));
        fs::create_dir_all(root.join("K/patches")).unwrap();
        fs::create_dir_all(root.join("K/xnu")).unwrap();
        fs::write(root.join("K/xnu/a.c"), "a\n").unwrap();
        fs::write(root.join("K/patches/series"), "").unwrap();
        let mut pin = Pin {
            path: String::from("K/xnu"),
            tree: String::from("t1"),
            patches: String::from("K/patches"),
        };
        let dest = root.join("build/src");
        copy(&root, &pin, &dest).unwrap();
        assert_eq!(fs::read_to_string(dest.join("a.c")).unwrap(), "a\n");
        copy(&root, &pin, &dest).expect("same inputs reuse the copy");
        pin.tree = String::from("t2");
        let err = copy(&root, &pin, &dest).unwrap_err();
        assert!(err.contains("E-STALE-COPY"), "{err}");
        fs::remove_dir_all(&root).ok();
    }
}
