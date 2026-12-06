// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Configure's own steps (WP1.5): the `unifdef` copies and the attribute
//! expansion `makedefs/MakeInc.rule` writes into the export and install
//! trees (`SFPINCFRAME_UNIFDEF`, `MakeInc.rule:305-309`), and the
//! `do_build_setup` generators of `bsd/sys/Makefile:353`.
//!
//! Planned today: `_posix_availability.h`, whose generator hard-codes its
//! POSIX values and needs no SDK. Not planned: the `unifdef` copies (they
//! need the configure step's flag set) and `_symbol_aliasing.h`, whose
//! generator exits without the SDK's `availability.pl`.

use super::Generate;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Generate>, String> {
    let _ = (target, tools);
    let mut edges = Vec::new();
    let posix = src.join("bsd/sys/make_posix_availability.sh");
    if posix.is_file() {
        let output = out.join("bsd/sys/_posix_availability.h");
        edges.push(Generate {
            outputs: vec![output.clone()],
            inputs: vec![posix.clone()],
            argv: vec![
                "/bin/bash".to_string(),
                posix.display().to_string(),
                output.display().to_string(),
            ],
        });
    }
    Ok(edges)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn kernel() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .and_then(Path::parent)
            .unwrap()
            .join("Kernel/xnu")
    }

    fn test_dir(name: &str) -> PathBuf {
        let path = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../../build/host/tests")
            .join(name);
        std::fs::create_dir_all(&path).unwrap();
        path
    }

    /// `bsd/sys/Makefile:346-353`: `_posix_availability.h` comes from
    /// `make_posix_availability.sh`, and `bsd/sys/cdefs.h:1017` includes it.
    /// The script takes one argument and hard-codes its values, so the edge
    /// runs on any host.
    #[test]
    fn posix_availability_is_planned_and_generated() {
        let out = test_dir("configure-posix");
        let src = kernel();
        let edges = plan(&src, &out, "arm64-ravynos", &BTreeMap::new()).unwrap();
        assert_eq!(edges.len(), 1, "one setup generator closes today");
        let edge = &edges[0];
        assert!(edge.outputs[0].ends_with("bsd/sys/_posix_availability.h"));
        assert_eq!(
            edge.inputs[0],
            src.join("bsd/sys/make_posix_availability.sh")
        );
        std::fs::create_dir_all(edge.outputs[0].parent().unwrap()).unwrap();
        let run = std::process::Command::new(&edge.argv[0])
            .args(&edge.argv[1..])
            .output()
            .unwrap();
        assert!(
            run.status.success(),
            "{}",
            String::from_utf8_lossy(&run.stderr)
        );
        let text = std::fs::read_to_string(&edge.outputs[0]).unwrap();
        assert!(
            text.contains("___POSIX_C_DEPRECATED_STARTING_200809L"),
            "_posix_availability.h has no 200809 entry"
        );
    }

    /// The other setup generator is not mechanical: `make_symbol_aliasing.sh`
    /// exits unless the SDK's `availability.pl` is executable, so planning an
    /// edge for it would only fail the build later. Nothing is planned.
    #[test]
    fn symbol_aliasing_is_not_planned() {
        let out = test_dir("configure-aliasing");
        let edges = plan(&kernel(), &out, "arm64-ravynos", &BTreeMap::new()).unwrap();
        assert!(
            !edges
                .iter()
                .any(|edge| edge.outputs[0].ends_with("_symbol_aliasing.h")),
            "a planned edge would fail on the missing availability.pl"
        );
    }
}
