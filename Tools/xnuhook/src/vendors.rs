// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The pruned list of the component's `VENDORS` entry (ADR-17). The request
//! carries no tree root, but S01 fixes `out` as `build/<target>/<name>` under
//! it, so `VENDORS` is found from `out`; the plan names it as an input, so a
//! change to the list re-runs the hook.

use serde::Deserialize;
use std::path::{Path, PathBuf};

#[derive(Deserialize)]
struct Vendors {
    #[serde(default)]
    vendor: Vec<Vendor>,
}

#[derive(Deserialize)]
struct Vendor {
    name: String,
    #[serde(default)]
    prune: Vec<String>,
}

/// `<root>/VENDORS`, where `out` is `<root>/build/<target>/<component>`
/// and absolute, as every request path is (S01).
pub fn path(out: &Path, target: &str, component: &str) -> Result<PathBuf, String> {
    let names: Vec<_> = out.iter().rev().take(3).collect();
    match (names.as_slice(), out.ancestors().nth(3)) {
        ([c, t, b], Some(root))
            if out.is_absolute() && *c == component && *t == target && *b == "build" =>
        {
            Ok(root.join("VENDORS"))
        }
        _ => Err(format!(
            "E-HOOK-REQUEST: out {} is not an absolute path ending in build/{target}/{component}",
            out.display()
        )),
    }
}

/// The paths, relative to the vendored tree, that `VENDORS` prunes for
/// `component`.
pub fn pruned(vendors: &Path, component: &str) -> Result<Vec<String>, String> {
    let text = std::fs::read_to_string(vendors)
        .map_err(|e| format!("E-HOOK-VENDORS: cannot read {}: {e}", vendors.display()))?;
    let parsed: Vendors =
        toml::from_str(&text).map_err(|e| format!("E-HOOK-VENDORS: {}: {e}", vendors.display()))?;
    parsed
        .vendor
        .into_iter()
        .find(|v| v.name == component)
        .map(|v| v.prune)
        .ok_or_else(|| {
            format!(
                "E-HOOK-VENDORS: {} has no entry named {component}",
                vendors.display()
            )
        })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn out_must_be_the_build_dir_of_the_request() {
        let ok = path(
            Path::new("/r/build/x86_64-ravynos/xnu"),
            "x86_64-ravynos",
            "xnu",
        );
        assert_eq!(ok, Ok(PathBuf::from("/r/VENDORS")));
        for out in [
            "/r/build/arm64-ravynos/xnu",
            "/r/obj/x86_64-ravynos/xnu",
            "/r/build/x86_64-ravynos/xnu/sub",
            "build/x86_64-ravynos/xnu",
            "/tmp/out",
        ] {
            let err = path(Path::new(out), "x86_64-ravynos", "xnu").unwrap_err();
            assert!(err.starts_with("E-HOOK-REQUEST"), "{out}: {err}");
        }
    }
}
