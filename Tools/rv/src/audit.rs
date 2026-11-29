// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
use crate::manifest::Manifest;
use std::collections::BTreeMap;
use std::path::Path;

/// The one licence policy lives in `license.rs`; the manifest check asks the
/// same judge a source header goes through, so the two cannot drift (GAP-56).
fn verdict(license: &str) -> Result<(), &'static str> {
    match crate::license::verdict(license.trim()) {
        Ok(()) => Ok(()),
        Err(id) if crate::license::prohibited(&id) => Err("is prohibited"),
        Err(_) => Err("is not on the accept list"),
    }
}

pub fn license(tree: &Path, manifests: &BTreeMap<String, Manifest>) -> Result<(), String> {
    let mut failures = Vec::new();
    for m in manifests.values() {
        if let Err(why) = verdict(&m.license) {
            failures.push(format!(
                "{}: manifest license '{}' {why}",
                m.name, m.license
            ));
        }
    }
    let mut vendored =
        crate::vendors::paths(tree).map_err(|e| format!("error: license audit: {e}"))?;
    vendored.extend(BUILD_OUTPUTS.iter().map(|p| p.to_string()));
    walk(tree, tree, &vendored, &mut failures);
    if failures.is_empty() {
        return Ok(());
    }
    let mut lines: Vec<String> = failures
        .iter()
        .map(|f| format!("error: license audit: {f}"))
        .collect();
    lines.push(format!(
        "       (Docs/design/05-build-system.md license audit gate; accepted: {})",
        crate::license::allowed_ids().join(", ")
    ));
    Err(lines.join("\n"))
}

/// Walks the whole tree, not only component directories: every file is either in a
/// tree pinned by `VENDORS` (its license comes from that entry) or carries its own
/// SPDX header (GAP-09, GAP-10).
fn walk(dir: &Path, root: &Path, vendored: &[String], failures: &mut Vec<String>) {
    let Ok(entries) = std::fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        let Some(name) = path.file_name().map(|n| n.to_string_lossy().to_string()) else {
            continue;
        };
        if name.starts_with('.') || name == "build" || name == "target" {
            continue;
        }
        let rel = path
            .strip_prefix(root)
            .unwrap_or(&path)
            .display()
            .to_string();
        if is_vendored(&rel, vendored) {
            continue;
        }
        if path.is_dir() {
            walk(&path, root, vendored, failures);
        } else if is_source(&name) && !is_fixture(&rel) {
            let Ok(text) = std::fs::read_to_string(&path) else {
                failures.push(format!("{rel}: unreadable as UTF-8"));
                continue;
            };
            check(&rel, &text, failures);
        }
    }
}

fn is_vendored(rel: &str, vendored: &[String]) -> bool {
    vendored
        .iter()
        .any(|v| rel == v || rel.starts_with(&format!("{v}/")))
}

/// The golden stubs mig writes for `trivial.defs`: they are compared byte for byte
/// with mig's output, which carries no SPDX line, so they cannot carry one either.
const FIXTURES: &[&str] = &["Tools/mig/tests/golden"];

/// Working copies and install prefixes the tool builds create; they are derived from
/// the vendored tree and never shipped.
const BUILD_OUTPUTS: &[&str] = &["Tools/mig/work", "Tools/mig/bin", "Tools/mig/libexec"];

fn is_fixture(rel: &str) -> bool {
    FIXTURES
        .iter()
        .any(|f| rel == *f || rel.starts_with(&format!("{f}/")))
}

fn is_source(name: &str) -> bool {
    matches!(
        name.rsplit('.').next(),
        Some("c") | Some("h") | Some("cpp") | Some("hpp") | Some("rs") | Some("m") | Some("mm")
    ) && name != "Cargo.toml"
}

fn check(rel: &str, text: &str, failures: &mut Vec<String>) {
    let needle = "SPDX-License-Identifier:";
    let Some(pos) = text.find(needle) else {
        failures.push(format!("{rel}: no SPDX-License-Identifier header"));
        return;
    };
    let header = text[pos + needle.len()..]
        .lines()
        .next()
        .unwrap_or_default()
        .trim_end_matches(['*', '/', '>'])
        .trim();
    if header.is_empty() {
        failures.push(format!("{rel}: no SPDX-License-Identifier header"));
        return;
    }
    // The same judge as a component source header, so a file outside a
    // component cannot slip a copyleft expression past the audit.
    match verdict(header) {
        Ok(()) => {}
        Err(reason) => failures.push(format!("{rel}: SPDX '{header}' {reason}")),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn copyleft_ids_are_refused_by_exact_id() {
        for id in [
            "GPL-2.0-only",
            "LGPL-2.1-or-later",
            "AGPL-3.0",
            "gpl-3.0",
            "GPL-2.0+",
        ] {
            assert_eq!(verdict(id), Err("is prohibited"), "{id} must be refused");
        }
    }

    /// GAP-56: a copyleft branch refuses the expression whatever the operator,
    /// and the message says so instead of blaming a permissive id.
    #[test]
    fn copyleft_under_or_is_refused_as_prohibited() {
        assert_eq!(verdict("Apache-2.0 OR GPL-2.0"), Err("is prohibited"));
    }

    /// SYSTEM-DESIGN.md 2.1 lists neither `Unlicense` nor a bare `BSD`, so a
    /// manifest holding either is refused; the SPDX clause ids are the names.
    #[test]
    fn lookalike_ids_are_not_accepted() {
        for id in ["BSD", "MIT-0", "Unlicense"] {
            assert_eq!(verdict(id), Err("is not on the accept list"), "{id}");
        }
    }

    /// ADR-24 lists BSD-4-Clause, so the audit must not refuse what the gates
    /// allow: the two used to disagree (the audit kept its own shorter list).
    /// The component licences SYSTEM-DESIGN.md 2.1 adds to the plain permissive
    /// ones must stay accepted: rv and the shell gates read one policy file, so
    /// this is a guard on that file, not a comparison of two copies.
    #[test]
    fn component_licences_stay_accepted() {
        for id in ["BSD-4-Clause", "APSL-1.2", "Unicode-3.0", "OpenSSL"] {
            assert!(verdict(id).is_ok(), "{id} is on the ADR-24 list");
        }
        assert!(verdict("MIT OR Apache-2.0").is_ok());
        assert!(verdict("MIT AND GPL-2.0-only").is_err());
    }

    #[test]
    fn only_the_golden_stubs_skip_the_spdx_check() {
        assert!(is_fixture("Tools/mig/tests/golden/trivialUser.c"));
        assert!(!is_fixture("Tools/mig/tests/goldenx/stub.c"));
        assert!(!is_fixture("Tools/mig/testsuite/stub.c"));
    }

    #[test]
    fn accept_list_matches_case_insensitively() {
        for id in ["BSD-2-Clause", "bsd-3-clause", "0BSD", "ISC", "OPENSSL"] {
            assert!(verdict(id).is_ok(), "{id} must be accepted");
        }
    }
}
