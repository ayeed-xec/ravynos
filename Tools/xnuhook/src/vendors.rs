// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The pruned list of the component's `VENDORS` entry (ADR-17). The request
//! carries no tree root, but S01 fixes where the request itself lies:
//! `build/<target>/<name>/request.json` under the root. `VENDORS` is found
//! from that path; the plan names it as an input, so a change to the list
//! re-runs the hook.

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

/// `<root>/VENDORS`, where `request` is the absolute
/// `<root>/build/<target>/<component>/request.json` S01 runs the hook on.
pub fn path(request: &Path, target: &str, component: &str) -> Result<PathBuf, String> {
    let names: Vec<_> = request.iter().rev().take(4).collect();
    match (names.as_slice(), request.ancestors().nth(4)) {
        ([r, c, t, b], Some(root))
            if request.is_absolute()
                && *r == "request.json"
                && *c == component
                && *t == target
                && *b == "build" =>
        {
            Ok(root.join("VENDORS"))
        }
        _ => Err(format!(
            "E-HOOK-REQUEST: {} is not an absolute path ending in build/{target}/{component}/request.json",
            request.display()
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
    fn the_request_must_lie_where_s01_runs_it() {
        let ok = path(
            Path::new("/r/build/x86_64-ravynos/xnu/request.json"),
            "x86_64-ravynos",
            "xnu",
        );
        assert_eq!(ok, Ok(PathBuf::from("/r/VENDORS")));
        for request in [
            "/r/build/arm64-ravynos/xnu/request.json",
            "/r/obj/x86_64-ravynos/xnu/request.json",
            "/r/build/x86_64-ravynos/xnu/sub/request.json",
            "/r/build/x86_64-ravynos/xnu/req.json",
            "build/x86_64-ravynos/xnu/request.json",
            "/tmp/request.json",
        ] {
            let err = path(Path::new(request), "x86_64-ravynos", "xnu").unwrap_err();
            assert!(err.starts_with("E-HOOK-REQUEST"), "{request}: {err}");
        }
    }
}
