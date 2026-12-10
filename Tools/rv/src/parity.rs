// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Framework parity: our declarations against Apple's public documentation
//! index, kept as names and counts only.
//!
//! `rv parity --framework foundation` reads the index over curl, counts the
//! `@interface` and `@protocol` declarations our headers supply, writes
//! `Docs/spec/parity/<framework>.md` and prints the table. `--check` compares
//! the supply now against a stored snapshot: a category that shrank or a
//! supplied name that disappeared is an error, a demand that grew is a
//! warning.

use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

const INDEX: &str = "https://developer.apple.com/tutorials/data/index/";
const SNAPSHOT_DIR: &str = "Docs/spec/parity";
const GENERATION: &str = "27.x index snapshot";
/// Types printed in this order; any other type the index grows follows,
/// alphabetically.
const DEMAND_ORDER: [&str; 7] = [
    "class",
    "protocol",
    "method",
    "property",
    "struct",
    "enum",
    "typealias",
];
const SUPPLY_KINDS: [&str; 2] = ["class", "protocol"];

struct Framework {
    /// The index name: `https://developer.apple.com/tutorials/data/index/<name>`.
    name: &'static str,
    /// The heading and snapshot name.
    title: &'static str,
    /// The directory under `Frameworks/` our headers live in, when we have one.
    supply: Option<&'static str>,
}

const FRAMEWORKS: [Framework; 6] = [
    Framework {
        name: "foundation",
        title: "Foundation",
        supply: Some("Foundation"),
    },
    Framework {
        name: "appkit",
        title: "AppKit",
        supply: Some("AppKit"),
    },
    Framework {
        name: "coregraphics",
        title: "CoreGraphics",
        supply: Some("CoreGraphics"),
    },
    Framework {
        name: "coretext",
        title: "CoreText",
        supply: Some("CoreText"),
    },
    Framework {
        name: "coredata",
        title: "Core Data",
        supply: None,
    },
    Framework {
        name: "quartzcore",
        title: "QuartzCore",
        supply: None,
    },
];

/// Our supply: declarations counted by kind, and the names behind the counts.
#[derive(Default)]
struct Supply {
    counts: BTreeMap<String, u64>,
    names: BTreeMap<String, BTreeSet<String>>,
}

/// What a stored snapshot says, read back for `--check`.
#[derive(Default)]
struct Snapshot {
    demand: BTreeMap<String, u64>,
    supply: BTreeMap<String, u64>,
    names: BTreeMap<String, BTreeSet<String>>,
}

/// `rv parity --framework <name>|all [--check]`.
pub fn run(tree: &Path, args: &[String]) -> Result<(), String> {
    let mut wanted: Vec<&Framework> = Vec::new();
    let mut all = false;
    let mut check = false;
    let mut rest = args.iter();
    while let Some(arg) = rest.next() {
        match arg.as_str() {
            "--framework" => {
                let name = rest.next().ok_or_else(|| {
                    String::from("error: E-CONFIG: parity: --framework needs a framework name")
                })?;
                if name == "all" {
                    all = true;
                } else {
                    let framework = FRAMEWORKS
                        .iter()
                        .find(|f| f.name == name.as_str())
                        .ok_or_else(|| {
                            format!("error: E-CONFIG: parity: unknown framework '{name}'")
                        })?;
                    if !wanted.iter().any(|w| w.name == framework.name) {
                        wanted.push(framework);
                    }
                }
            }
            "--check" => check = true,
            other => {
                return Err(format!(
                    "error: E-CONFIG: parity: unknown argument '{other}'"
                ))
            }
        }
    }
    if wanted.is_empty() && !all {
        return Err(String::from(
            "error: E-CONFIG: parity needs --framework <name>|all",
        ));
    }
    let dir = tree.join(SNAPSHOT_DIR);
    if all {
        for framework in &FRAMEWORKS {
            if !check || Snapshot::path(&dir, framework).is_file() {
                if !wanted.iter().any(|w| w.name == framework.name) {
                    wanted.push(framework);
                }
            }
        }
        if wanted.is_empty() {
            return Err(format!(
                "error: E-PARITY: no snapshots in {} to check",
                dir.display()
            ));
        }
    }
    if check {
        check_snapshots(tree, &dir, &wanted)
    } else {
        write_snapshots(tree, &dir, &wanted)
    }
}

impl Snapshot {
    fn path(dir: &Path, framework: &Framework) -> PathBuf {
        dir.join(format!("{}.md", framework.name))
    }
}

fn write_snapshots(tree: &Path, dir: &Path, wanted: &[&Framework]) -> Result<(), String> {
    let date = today();
    for framework in wanted {
        let demand = fetch_demand(framework)
            .map_err(|e| format!("error: E-PARITY: {}: {e}", framework.name))?;
        let supply = measure(tree, framework)?;
        let text = render(framework, &date, &demand, &supply);
        fs::create_dir_all(dir).map_err(|e| format!("error: E-PARITY: {}: {e}", dir.display()))?;
        let path = Snapshot::path(dir, framework);
        fs::write(&path, &text).map_err(|e| format!("error: E-PARITY: {}: {e}", path.display()))?;
        print!("{text}");
    }
    Ok(())
}

fn check_snapshots(tree: &Path, dir: &Path, wanted: &[&Framework]) -> Result<(), String> {
    let mut errors: Vec<String> = Vec::new();
    for framework in wanted {
        let path = Snapshot::path(dir, framework);
        let stored = read_snapshot(&path)?;
        let supply = measure(tree, framework)?;
        let mut failed = false;

        for kind in SUPPLY_KINDS {
            let had = stored.supply.get(kind).copied().unwrap_or(0);
            let now = supply.counts.get(kind).copied().unwrap_or(0);
            if now < had {
                errors.push(format!(
                    "error: E-PARITY: {}: {kind} supply decreased: {had} -> {now}",
                    framework.name
                ));
                failed = true;
            }
        }
        for (kind, names) in &stored.names {
            let now = supply.names.get(kind);
            for name in names {
                if !now.is_some_and(|set| set.contains(name)) {
                    errors.push(format!(
                        "error: E-PARITY: {}: supplied {kind} '{name}' is gone",
                        framework.name
                    ));
                    failed = true;
                }
            }
        }

        match fetch_demand(framework) {
            Ok(demand) => {
                for kind in ordered_types(&stored.demand) {
                    let had = stored.demand.get(&kind).copied().unwrap_or(0);
                    let now = demand.get(&kind).copied().unwrap_or(0);
                    if now > had {
                        println!(
                            "warning: {}: demand {kind} grew: {had} -> {now}",
                            framework.name
                        );
                    } else if now < had {
                        println!(
                            "warning: {}: demand {kind} fell: {had} -> {now}",
                            framework.name
                        );
                    }
                }
                for kind in ordered_types(&demand) {
                    if !stored.demand.contains_key(&kind) {
                        println!("warning: {}: demand type {kind} appeared", framework.name);
                    }
                }
            }
            Err(reason) => println!(
                "warning: {}: the index could not be read ({reason}); demand is the stored snapshot",
                framework.name
            ),
        }

        let class = supply.counts.get("class").copied().unwrap_or(0);
        let protocol = supply.counts.get("protocol").copied().unwrap_or(0);
        println!(
            "parity: {}: supply class {class}, protocol {protocol}{}",
            framework.name,
            if failed { " (REGRESSED)" } else { "" }
        );
    }
    if errors.is_empty() {
        Ok(())
    } else {
        Err(errors.join("\n"))
    }
}

fn ordered_types(counts: &BTreeMap<String, u64>) -> Vec<String> {
    let mut types: Vec<String> = DEMAND_ORDER
        .iter()
        .filter(|kind| counts.contains_key(**kind))
        .map(|kind| kind.to_string())
        .collect();
    for kind in counts.keys() {
        if !DEMAND_ORDER.iter().any(|ordered| ordered == kind) {
            types.push(kind.clone());
        }
    }
    types
}

fn render(
    framework: &Framework,
    date: &str,
    demand: &BTreeMap<String, u64>,
    supply: &Supply,
) -> String {
    let mut out = String::new();
    out.push_str("<!-- SPDX-License-Identifier: BSD-2-Clause -->\n");
    out.push_str("<!-- Copyright (c) 2026 The ravynOS Authors -->\n\n");
    out.push_str(&format!("# Parity: {}\n\n", framework.title));
    out.push_str(&format!("Generation: {GENERATION} {date}\n\n"));
    out.push_str(
        "Demand counts nodes of Apple's public documentation index by type. Supply counts the \
         `@interface` and `@protocol` declarations in our headers under \
         `Frameworks/<framework>/include` and `upstream`. Names and counts only.\n\n",
    );

    out.push_str("## Demand\n\n| type | count |\n| --- | ---: |\n");
    for kind in ordered_types(demand) {
        out.push_str(&format!(
            "| {kind} | {} |\n",
            demand.get(&kind).copied().unwrap_or(0)
        ));
    }
    let total: u64 = demand.values().sum();
    out.push_str(&format!("| total | {total} |\n\n"));

    out.push_str("## Supply\n\n| declaration | count |\n| --- | ---: |\n");
    let mut supplied = 0;
    for kind in SUPPLY_KINDS {
        let count = supply.counts.get(kind).copied().unwrap_or(0);
        supplied += count;
        out.push_str(&format!("| {kind} | {count} |\n"));
    }
    out.push_str(&format!("| total | {supplied} |\n\n"));

    out.push_str("## Gap\n\n| kind | demand | supply | gap |\n| --- | ---: | ---: | ---: |\n");
    for kind in SUPPLY_KINDS {
        let wanted = demand.get(kind).copied().unwrap_or(0);
        let have = supply.counts.get(kind).copied().unwrap_or(0);
        out.push_str(&format!(
            "| {kind} | {wanted} | {have} | {} |\n",
            wanted.saturating_sub(have)
        ));
    }
    out.push('\n');

    out.push_str("## Supplied names\n\n");
    for kind in SUPPLY_KINDS {
        let names = supply.names.get(kind);
        let joined = names
            .map(|set| set.iter().cloned().collect::<Vec<_>>().join(" "))
            .unwrap_or_default();
        out.push_str(&format!("{kind}: {joined}\n"));
    }
    out
}

fn read_snapshot(path: &Path) -> Result<Snapshot, String> {
    let text = fs::read_to_string(path).map_err(|e| {
        format!(
            "error: E-PARITY: {}: {e} (run rv parity --framework <name> to write it)",
            path.display()
        )
    })?;
    let mut snapshot = Snapshot::default();
    let mut section = String::new();
    for line in text.lines() {
        if let Some(heading) = line.strip_prefix("## ") {
            section = heading.trim().to_string();
            continue;
        }
        match section.as_str() {
            "Demand" | "Supply" => {
                if let Some((kind, count)) = table_row(line) {
                    if section == "Demand" {
                        snapshot.demand.insert(kind, count);
                    } else {
                        snapshot.supply.insert(kind, count);
                    }
                }
            }
            "Supplied names" => {
                let mut found = None;
                for kind in SUPPLY_KINDS {
                    if let Some(rest) = line.strip_prefix(&format!("{kind}: ")) {
                        found = Some((kind, rest));
                    }
                }
                if let Some((kind, rest)) = found {
                    let set = snapshot.names.entry(kind.to_string()).or_default();
                    for name in rest.split_whitespace() {
                        set.insert(name.to_string());
                    }
                }
            }
            _ => {}
        }
    }
    if snapshot.demand.is_empty() || snapshot.supply.is_empty() {
        return Err(format!(
            "error: E-PARITY: {} is not a parity snapshot",
            path.display()
        ));
    }
    Ok(snapshot)
}

fn table_row(line: &str) -> Option<(String, u64)> {
    let cells: Vec<&str> = line.trim().strip_prefix('|')?.split('|').collect();
    if cells.len() < 2 {
        return None;
    }
    let kind = cells[0].trim();
    if kind.is_empty() || kind == "total" || kind == "type" || kind == "declaration" {
        return None;
    }
    let count: u64 = cells[1].trim().parse().ok()?;
    Some((kind.to_string(), count))
}

/// Every node of the index that has both a title and a type, counted by type.
fn count_nodes(value: &serde_json::Value, counts: &mut BTreeMap<String, u64>) {
    match value {
        serde_json::Value::Object(map) => {
            if let (Some(serde_json::Value::String(title)), Some(serde_json::Value::String(kind))) =
                (map.get("title"), map.get("type"))
            {
                if !title.is_empty() {
                    *counts.entry(kind.clone()).or_insert(0) += 1;
                }
            }
            for child in map.values() {
                count_nodes(child, counts);
            }
        }
        serde_json::Value::Array(items) => {
            for item in items {
                count_nodes(item, counts);
            }
        }
        _ => {}
    }
}

fn fetch_demand(framework: &Framework) -> Result<BTreeMap<String, u64>, String> {
    let url = format!("{INDEX}{}", framework.name);
    let output = Command::new("curl")
        .args(["-fsSL", "--retry", "2", "--max-time", "120", &url])
        .output()
        .map_err(|e| format!("curl is required to read {url}: {e}"))?;
    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        return Err(format!(
            "curl {url} exited {}: {}",
            output.status,
            stderr.trim()
        ));
    }
    let index: serde_json::Value = serde_json::from_slice(&output.stdout)
        .map_err(|e| format!("the index at {url} is not JSON: {e}"))?;
    let mut counts = BTreeMap::new();
    count_nodes(&index, &mut counts);
    if counts.is_empty() {
        return Err(format!("the index at {url} had no titled nodes"));
    }
    Ok(counts)
}

fn measure(tree: &Path, framework: &Framework) -> Result<Supply, String> {
    let mut supply = Supply::default();
    if let Some(dir) = framework.supply {
        let base = tree.join("Frameworks").join(dir);
        let include = base.join("include");
        let upstream = base.join("upstream");
        if !include.is_dir() && !upstream.is_dir() {
            return Err(format!(
                "error: E-PARITY: {}: neither {} nor {} is a directory",
                framework.name,
                include.display(),
                upstream.display()
            ));
        }
        let mut files = Vec::new();
        headers(&include, 0, &mut files);
        headers(&upstream, 0, &mut files);
        for file in files {
            let bytes =
                fs::read(&file).map_err(|e| format!("error: E-PARITY: {}: {e}", file.display()))?;
            let text = String::from_utf8_lossy(&bytes);
            for (kind, name) in declarations(&text) {
                *supply.counts.entry(kind.to_string()).or_insert(0) += 1;
                supply
                    .names
                    .entry(kind.to_string())
                    .or_default()
                    .insert(name);
            }
        }
    }
    for kind in SUPPLY_KINDS {
        supply.counts.entry(kind.to_string()).or_insert(0);
    }
    Ok(supply)
}

fn headers(root: &Path, depth: usize, out: &mut Vec<PathBuf>) {
    if depth > 16 {
        return;
    }
    let Ok(entries) = fs::read_dir(root) else {
        return;
    };
    let mut entries: Vec<_> = entries.flatten().collect();
    entries.sort_by_key(|entry| entry.file_name());
    for entry in entries {
        let Ok(kind) = entry.file_type() else {
            continue;
        };
        if kind.is_symlink() {
            continue;
        }
        let path = entry.path();
        if kind.is_dir() {
            if !entry.file_name().to_string_lossy().starts_with('.') {
                headers(&path, depth + 1, out);
            }
        } else if is_header(&path) {
            out.push(path);
        }
    }
}

fn is_header(path: &Path) -> bool {
    path.extension()
        .and_then(|extension| extension.to_str())
        .is_some_and(|extension| {
            ["h", "hh", "hpp", "hxx"]
                .iter()
                .any(|suffix| extension.eq_ignore_ascii_case(suffix))
        })
}

/// `@interface <name>` and `@protocol <name>` in a header's text, with the
/// category, protocol conformance and trailing brace stripped from the name.
fn declarations(text: &str) -> Vec<(&'static str, String)> {
    let mut found = Vec::new();
    for line in text.lines() {
        let trimmed = line.trim_start();
        if trimmed.starts_with("//") || trimmed.starts_with("/*") || trimmed.starts_with('*') {
            continue;
        }
        for (token, kind) in [("@interface", "class"), ("@protocol", "protocol")] {
            let mut from = 0;
            while let Some(offset) = line[from..].find(token) {
                let at = from + offset;
                let after = at + token.len();
                let boundary = line[..at]
                    .chars()
                    .next_back()
                    .map_or(true, |c| !(c.is_alphanumeric() || c == '_'));
                if boundary && line[after..].starts_with(char::is_whitespace) {
                    if let Some(name) = name_after(&line[after..]) {
                        found.push((kind, name));
                    }
                }
                from = after;
            }
        }
    }
    found
}

fn name_after(rest: &str) -> Option<String> {
    let name: String = rest
        .trim_start()
        .chars()
        .take_while(|c| c.is_alphanumeric() || *c == '_' || *c == '$')
        .collect();
    (!name.is_empty()).then_some(name)
}

fn today() -> String {
    Command::new("date")
        .arg("+%Y-%m-%d")
        .output()
        .ok()
        .filter(|output| output.status.success())
        .map(|output| String::from_utf8_lossy(&output.stdout).trim().to_string())
        .filter(|date| !date.is_empty())
        .unwrap_or_else(|| String::from("unknown"))
}
