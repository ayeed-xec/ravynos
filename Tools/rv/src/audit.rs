// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
use crate::manifest::Manifest;
use std::collections::BTreeMap;
use std::path::Path;

/// The one licence policy lives in `license.rs`; this module asks it so the
/// audit and the graph check cannot disagree about what is acceptable.
/// The licence expression without trailing comments, compared case-insensitively.
fn normalize(license: &str) -> String {
    license.trim().to_lowercase()
}

fn verdict(license: &str) -> Result<(), &'static str> {
    let raw = license.trim();
    let upper = raw.to_ascii_uppercase();
    if upper.contains(" OR ") || upper.contains(" AND ") || upper.contains(" WITH ") {
        let names_copyleft = raw
            .split(|c: char| c.is_whitespace() || c == '(' || c == ')')
            .any(crate::license::prohibited);
        if names_copyleft {
            return Err("is not on the accept list");
        }
        return crate::license::verdict(raw).map_err(|_| "is not on the accept list");
    }
    let id = normalize(raw);
    if crate::license::prohibited(&id) {
        return Err("is prohibited");
    }
    if crate::license::allowed(&id) {
        return Ok(());
    }
    Err("is not on the accept list")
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
        crate::license::ALLOW.join(", ")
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
        } else if is_source(&name) && !is_generated(&rel) {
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

/// Trees that are inputs to a tool's own tests: Apple-derived fixture headers the
/// mig harness compiles. They are never linked into a product, so their licence comes
/// from upstream, not from an SPDX line we would be inventing (GAP-11 tracks moving
/// them under `upstream/`).
const FIXTURES: &[&str] = &["Tools/mig/tests"];

/// Working copies and install prefixes the tool builds create; they are derived from
/// the vendored tree and never shipped.
const BUILD_OUTPUTS: &[&str] = &["Tools/mig/work", "Tools/mig/bin", "Tools/mig/libexec"];

fn is_generated(rel: &str) -> bool {
    rel.split('/').any(|c| c == "generated") || FIXTURES.iter().any(|f| rel.starts_with(f))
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
    if crate::license::verdict(header).is_err() {
        failures.push(format!("{rel}: SPDX '{header}' is not acceptable"));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn copyleft_ids_are_refused_by_exact_id() {
        for id in ["GPL-2.0-only", "LGPL-2.1-or-later", "AGPL-3.0", "gpl-3.0"] {
            assert!(verdict(id).is_err(), "{id} must be refused");
        }
    }

    #[test]
    fn lookalike_ids_are_not_accepted() {
        for id in ["BSD", "MIT-0", "Apache-2.0 OR GPL-2.0"] {
            assert_eq!(verdict(id), Err("is not on the accept list"), "{id}");
        }
    }

    /// ADR-24 lists BSD-4-Clause, so the audit must not refuse what the gates
    /// allow: the two used to disagree (the audit kept its own shorter list).
    #[test]
    fn accept_list_matches_the_gate_allowlist() {
        for id in ["BSD-4-Clause", "APSL-1.2", "Unicode-3.0", "OpenSSL"] {
            assert!(verdict(id).is_ok(), "{id} is on the ADR-24 list");
        }
        assert!(verdict("MIT OR Apache-2.0").is_ok());
        assert!(verdict("MIT AND GPL-2.0-only").is_err());
    }

    #[test]
    fn accept_list_matches_case_insensitively() {
        for id in ["BSD-2-Clause", "bsd-3-clause", "0BSD", "ISC", "Unlicense"] {
            assert!(verdict(id).is_ok(), "{id} must be accepted");
        }
    }
}
