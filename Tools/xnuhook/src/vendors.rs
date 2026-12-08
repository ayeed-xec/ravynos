// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The pruned list of the `VENDORS` entry the component builds from
//! (ADR-17). The request carries no tree root, but S01 fixes where the
//! request itself lies: `build/<target>/<name>/request.json` under the root.
//! `VENDORS` and the component's manifest are found from that path; the plan
//! names both as inputs, so a change to the list or to `source_root` re-runs
//! the hook.

use serde::Deserialize;
use std::path::{Path, PathBuf};

/// The `xnu` manifest, at the place S05 gives it.
pub const MANIFEST: &str = "Kernel/manifest.toml";

#[derive(Deserialize)]
struct Manifest {
    name: String,
    #[serde(default)]
    source_root: String,
}

#[derive(Deserialize)]
struct Vendors {
    #[serde(default)]
    vendor: Vec<Vendor>,
}

#[derive(Deserialize)]
pub struct Vendor {
    path: String,
    #[serde(default)]
    prune: Vec<String>,
    #[serde(default)]
    fetch: bool,
}

/// The tree root, where `request` is `<root>/<build>/<target>/<component>/
/// request.json`, the path S01 runs the hook on. The path is resolved first,
/// `..` and symlinks included, so the root is the real tree rv canonicalized
/// and not a name that only looks like one. The directory the root is built in
/// carries no meaning here: `build/` is the default, `RV_BUILD_DIR` names
/// another, and both give the same `<root>/<target>/<component>/request.json`.
pub fn root(request: &Path, target: &str, component: &str) -> Result<PathBuf, String> {
    let request = std::fs::canonicalize(request)
        .map_err(|e| format!("E-HOOK-REQUEST: {}: {e}", request.display()))?;
    let names: Vec<_> = request.iter().rev().take(3).collect();
    match names.as_slice() {
        [r, c, t] if *r == "request.json" && *c == component && *t == target => {}
        _ => {
            return Err(format!(
                "E-HOOK-REQUEST: {} does not end in <build>/{target}/{component}/request.json",
                request.display()
            ))
        }
    }
    // The build directory may be more than one component
    // (`RV_BUILD_DIR=.scratch/<what>/<run>`), so the tree is found the way rv
    // finds it: the nearest ancestor holding the manifest graph.
    for dir in request.ancestors().skip(3) {
        if dir.join("Kernel").join("manifest.toml").is_file() {
            return Ok(dir.to_path_buf());
        }
    }
    Err(format!(
        "E-HOOK-REQUEST: {} is not under a tree holding Kernel/manifest.toml",
        request.display()
    ))
}

fn read<T: serde::de::DeserializeOwned>(path: &Path, code: &str) -> Result<T, String> {
    let text = std::fs::read_to_string(path)
        .map_err(|e| format!("{code}: cannot read {}: {e}", path.display()))?;
    toml::from_str(&text).map_err(|e| format!("{code}: {}: {e}", path.display()))
}

/// The `source_root` of `component`'s manifest.
pub fn source_root(manifest: &Path, component: &str) -> Result<String, String> {
    let m: Manifest = read(manifest, "E-HOOK-MANIFEST")?;
    if m.name != component || m.source_root.is_empty() {
        return Err(format!(
            "E-HOOK-MANIFEST: {} has no source_root for component {component}",
            manifest.display()
        ));
    }
    Ok(m.source_root)
}

/// The entry rv pins `source_root` with (rv's `vendors::pin_for`): the first
/// one not fetched whose `path` is `source_root` or a directory above it.
pub fn entry(vendors: &Path, source_root: &str) -> Result<Vendor, String> {
    let parsed: Vendors = read(vendors, "E-HOOK-VENDORS")?;
    parsed
        .vendor
        .into_iter()
        .filter(|v| !v.fetch)
        .find(|v| source_root == v.path || source_root.starts_with(&format!("{}/", v.path)))
        .ok_or_else(|| {
            format!(
                "E-HOOK-VENDORS: {} has no entry for {source_root}",
                vendors.display()
            )
        })
}

/// Where `vendor`'s pruned files would lie in `src`, which is the vendored
/// tree or rv's copy of it: the grammars' paths are relative to its top, so
/// `source_root` must be the vendored path itself.
pub fn pruned(src: &Path, source_root: &str, vendor: &Vendor) -> Result<Vec<PathBuf>, String> {
    if source_root != vendor.path {
        return Err(format!(
            "E-HOOK-MANIFEST: source_root {source_root} is not the vendored path {}",
            vendor.path
        ));
    }
    vendor
        .prune
        .iter()
        .map(|p| {
            // rv vendors check refuses the same paths.
            if p.is_empty() || p.starts_with('/') || p.split('/').any(|c| c == "..") {
                Err(format!(
                    "E-HOOK-VENDORS: prune path '{p}' must stay inside '{}'",
                    vendor.path
                ))
            } else {
                Ok(src.join(p))
            }
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn scratch(test: &str) -> PathBuf {
        let dir = crate::test_dir(test);
        std::fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[derive(Deserialize)]
    struct PinCases {
        vendors: String,
        case: Vec<PinCase>,
    }

    #[derive(Deserialize)]
    struct PinCase {
        source_root: String,
        pin: Option<String>,
    }

    /// `entry` repeats rv's `vendors::pin_for`; rv's tests hold that to the
    /// same cases, so the two pick the same entry for every one of them.
    #[test]
    fn the_entry_is_the_one_rv_pins() {
        let fixture =
            Path::new(env!("CARGO_MANIFEST_DIR")).join("../../Tests/fixtures/vendors-pin.toml");
        let cases: PinCases = toml::from_str(&std::fs::read_to_string(fixture).unwrap()).unwrap();
        let file = scratch("pin").join("VENDORS");
        std::fs::write(&file, &cases.vendors).unwrap();
        for case in cases.case {
            let found = match entry(&file, &case.source_root) {
                Ok(v) => Some(v.path),
                Err(e) if e.contains(" has no entry for ") => None,
                Err(e) => panic!("{}: {e}", case.source_root),
            };
            assert_eq!(found, case.pin, "{}", case.source_root);
        }
    }

    #[test]
    fn the_request_must_lie_where_s01_runs_it() {
        let tree = std::fs::canonicalize(scratch("root")).unwrap();
        std::fs::create_dir_all(tree.join("Kernel")).unwrap();
        std::fs::write(tree.join("Kernel/manifest.toml"), "").unwrap();
        let file = |rel: &str| {
            let path = tree.join(rel);
            std::fs::create_dir_all(path.parent().unwrap()).unwrap();
            std::fs::write(&path, "{}").unwrap();
            path
        };
        let request = file("build/x86_64-ravynos/xnu/request.json");
        assert_eq!(root(&request, "x86_64-ravynos", "xnu"), Ok(tree.clone()));
        // `..` is resolved, not counted as a directory of the layout.
        let dotted = tree.join("build/x86_64-ravynos/xnu/../xnu/request.json");
        assert_eq!(root(&dotted, "x86_64-ravynos", "xnu"), Ok(tree.clone()));
        // The directory the root is built in is not part of the contract:
        // `RV_BUILD_DIR` may name any of them (AGENTS.md), and the answer is
        // still the same tree root.
        let elsewhere = file("obj/x86_64-ravynos/xnu/request.json");
        assert_eq!(root(&elsewhere, "x86_64-ravynos", "xnu"), Ok(tree.clone()));
        for rel in [
            "build/arm64-ravynos/xnu/request.json",
            "build/x86_64-ravynos/xnu/sub/request.json",
            "build/x86_64-ravynos/xnu/req.json",
            "missing/request.json",
        ] {
            let request = if rel.starts_with("missing") {
                tree.join(rel)
            } else {
                file(rel)
            };
            let err = root(&request, "x86_64-ravynos", "xnu").unwrap_err();
            assert!(err.starts_with("E-HOOK-REQUEST"), "{rel}: {err}");
        }
    }

    /// The manifest must be the component's own and name its source.
    #[test]
    fn a_manifest_without_the_components_source_root_is_refused() {
        let file = scratch("manifest").join("manifest.toml");
        for (case, text) in [
            (
                "other name",
                "name = \"libhello\"\nsource_root = \"Kernel/xnu\"\n",
            ),
            ("no source_root", "name = \"xnu\"\n"),
        ] {
            std::fs::write(&file, text).unwrap();
            let err = source_root(&file, "xnu").unwrap_err();
            assert!(err.starts_with("E-HOOK-MANIFEST"), "{case}: {err}");
        }
    }

    #[test]
    fn a_source_root_below_the_vendored_path_is_refused() {
        let vendor = Vendor {
            path: String::from("Kernel/xnu"),
            prune: Vec::new(),
            fetch: false,
        };
        let err = pruned(
            Path::new("/r/Kernel/xnu/libkern"),
            "Kernel/xnu/libkern",
            &vendor,
        )
        .err()
        .unwrap();
        assert!(err.starts_with("E-HOOK-MANIFEST"), "{err}");
    }

    /// rv builds from the entry this one names, so a VENDORS the hook cannot
    /// read, or one without that entry, stops the plan. A fetched tree is
    /// never a component's source, as in rv.
    #[test]
    fn vendors_without_the_entry_is_refused() {
        let dir = scratch("vendors");
        for (case, text) in [
            ("unreadable", None),
            ("not TOML", Some("[[vendor]\n")),
            (
                "other path",
                Some("[[vendor]]\npath = \"Kernel/xnu-old\"\n"),
            ),
            ("name prefix", Some("[[vendor]]\npath = \"Kernel/xn\"\n")),
            (
                "fetched",
                Some("[[vendor]]\npath = \"Kernel\"\nfetch = true\n"),
            ),
        ] {
            let file = dir.join(case);
            if let Some(text) = text {
                std::fs::write(&file, text).unwrap();
            }
            let err = entry(&file, "Kernel/xnu").err().unwrap();
            assert!(err.starts_with("E-HOOK-VENDORS"), "{case}: {err}");
        }
    }

    /// A prune path outside the vendored tree names some other file, which
    /// would turn the pruned check into a false E-PRUNED or a false pass.
    #[test]
    fn a_prune_path_outside_the_vendored_tree_is_refused() {
        for bad in ["/etc/passwd", "../VENDORS", "libkern/../../x", ""] {
            let vendor = Vendor {
                path: String::from("Kernel/xnu"),
                prune: vec![String::from(bad)],
                fetch: false,
            };
            let err = pruned(Path::new("/r/Kernel/xnu"), "Kernel/xnu", &vendor).unwrap_err();
            assert!(err.starts_with("E-HOOK-VENDORS"), "{bad:?}: {err}");
        }
    }
}
