// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The XNU parsers upstream ships as Bison output (ADR-17). The shipped copies
//! are pruned from `Kernel/xnu` (VENDORS `prune`); these edges regenerate them
//! with byacc from the grammars, and only that output may be compiled.

use crate::Generate;
use std::path::{Path, PathBuf};

/// (grammar, symbol prefix, output). Each grammar's header comment names its
/// prefix (`bison -p OSUnserialize`, `bison -p OSUnserializeXML`): both
/// parsers link into one kernel, so an unprefixed `yyparse` would clash. The
/// XML grammar declares `%pure_parser` itself, so no `-P` is passed.
const GRAMMARS: &[(&str, &str, &str)] = &[
    (
        "libkern/c++/OSUnserialize.y",
        "OSUnserialize",
        "OSUnserialize.cpp",
    ),
    (
        "libkern/c++/OSUnserializeXML.y",
        "OSUnserializeXML",
        "OSUnserializeXMLSharedImplementation.h",
    ),
];

/// The byacc edges, refused if a `pruned` file exists: rv's copy starts
/// from the pruned tree, so such a file came back through a patch.
pub fn plan(
    src: &Path,
    out: &Path,
    byacc: &Path,
    pruned: &[PathBuf],
) -> Result<Vec<Generate>, String> {
    if let Some(stale) = pruned.iter().find(|p| p.exists()) {
        return Err(format!(
            "E-PRUNED: {} is pruned in VENDORS and must stay out of the tree (ADR-17)",
            stale.display()
        ));
    }
    let mut edges = Vec::new();
    for (grammar, prefix, output) in GRAMMARS {
        let input = src.join(grammar);
        if !input.is_file() {
            return Err(format!("E-HOOK-SOURCE: {} does not exist", input.display()));
        }
        let output = out.join("parsers").join(output);
        edges.push(Generate {
            argv: vec![
                byacc.display().to_string(),
                "-p".to_string(),
                prefix.to_string(),
                "-o".to_string(),
                output.display().to_string(),
                input.display().to_string(),
            ],
            outputs: vec![output],
            inputs: vec![input],
        });
    }
    Ok(edges)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    /// A tree under a directory of its own for each test and test run, holding
    /// the `grammars` given.
    fn fake_xnu(test: &str, grammars: &[(&str, &str, &str)]) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("xnuhook-unit-{}-{test}", std::process::id()));
        for (grammar, _, _) in grammars {
            let path = dir.join(grammar);
            fs::create_dir_all(path.parent().unwrap()).unwrap();
            fs::write(path, "%%\n").unwrap();
        }
        dir
    }

    #[test]
    fn each_grammar_gets_its_own_prefix() {
        let src = fake_xnu("prefix", GRAMMARS);
        let edges = plan(&src, Path::new("/o"), Path::new("/t/byacc"), &[]).unwrap();
        assert_eq!(edges.len(), 2);
        assert_eq!(edges[0].argv[1..3], ["-p", "OSUnserialize"]);
        assert_eq!(edges[1].argv[1..3], ["-p", "OSUnserializeXML"]);
        assert_eq!(
            edges[1].outputs,
            [PathBuf::from(
                "/o/parsers/OSUnserializeXMLSharedImplementation.h"
            )]
        );
        assert!(edges.iter().all(|e| !e.argv.contains(&"-P".to_string())));
    }

    #[test]
    fn a_pruned_file_that_came_back_is_refused() {
        let src = fake_xnu("pruned", GRAMMARS);
        let stale = "iokit/System/OSUnserializeXMLSharedImplementation.h";
        let path = src.join(stale);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(&path, "bison output").unwrap();
        let pruned = [src.join("libkern/c++/OSUnserialize.cpp"), src.join(stale)];
        let err = plan(&src, Path::new("/o"), Path::new("byacc"), &pruned).unwrap_err();
        assert!(err.starts_with("E-PRUNED"), "{err}");
        assert!(plan(&src, Path::new("/o"), Path::new("byacc"), &pruned[..1]).is_ok());
    }

    #[test]
    fn a_missing_grammar_is_an_error() {
        let src = fake_xnu("missing", &GRAMMARS[..1]);
        let err = plan(&src, Path::new("/o"), Path::new("byacc"), &[]).unwrap_err();
        assert!(err.starts_with("E-HOOK-SOURCE"), "{err}");
    }
}
