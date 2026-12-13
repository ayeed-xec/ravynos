// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Header index and include preflight.
//!
//! A component's include roots export headers under include names (`-I <dir>`
//! puts `<dir>/bsd/sys/proc.h` behind `<bsd/sys/proc.h>`). `Index` names every
//! header in a set of roots, plus the files generate/export edges will write,
//! so a name either resolves to an exported header, a generated one, or, for a
//! quoted include, to a header sitting next to the includer (an `Adjacent`
//! entry: the export set has a hole). When two roots hold the same name the
//! first root wins, exactly as the compiler searches, and the loser is
//! recorded as shadowed: include-order-dependent correctness is what this is
//! meant to expose.
//!
//! `preflight` walks one compile edge's include closure, quoted rule first
//! (the includer's directory, then the roots), angled through the roots only,
//! `.include "x.s"` for assembler sources, and reports every name that
//! resolves to nothing with its site count and first `path:line`. It is a
//! report: `--strict` turns an unresolved name or a `-I` directory that does
//! not exist into `E-MISSING-HEADER`.

use crate::hook;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet, VecDeque};
use std::fs;
use std::path::{Component, Path, PathBuf};
use std::rc::Rc;

const HEADER_SUFFIXES: &[&str] = &["h", "hh", "hpp", "hxx"];
const HOST_INCLUDE_DIRS: &[&str] = &["/usr/include", "/usr/local/include"];
/// Headers the compiler provides for any target, kernel targets included.
const FREESTANDING_HEADERS: &[&str] = &[
    "float.h",
    "limits.h",
    "stdarg.h",
    "stdbool.h",
    "stddef.h",
    "stdint.h",
];
const MAX_WALK_DEPTH: usize = 64;
const MAX_INCLUDE_DEPTH: usize = 64;
const MAX_FILE_BYTES: u64 = 4 << 20;

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Kind {
    /// A header's name inside an include root.
    Exported,
    /// A file a generate/export edge writes before compile.
    Generated,
    /// A header next to the includer, reachable only by the quoted rule.
    Adjacent,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Counts {
    pub names: usize,
    pub exported: usize,
    pub generated: usize,
    pub adjacent: usize,
    pub shadowed: usize,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Resolution {
    pub kind: Kind,
    pub path: PathBuf,
}

/// Include names exported by a list of roots, in `-I` order.
#[derive(Debug, Default)]
pub struct Index {
    roots: Vec<PathBuf>,
    exported: BTreeMap<String, PathBuf>,
    generated: BTreeMap<String, PathBuf>,
    shadowed: BTreeMap<String, Vec<PathBuf>>,
}

impl Index {
    pub fn new(roots: &[PathBuf], generated: &[PathBuf]) -> Index {
        let mut index = Index {
            roots: roots.to_vec(),
            ..Index::default()
        };
        for root in roots {
            let mut files = Vec::new();
            walk(root, root, 0, &mut files);
            files.sort();
            for (name, path) in files {
                match index.exported.get(&name) {
                    Some(first) if *first != path => index.record_shadowed(&name, path),
                    Some(_) => {}
                    None => {
                        index.exported.insert(name, path);
                    }
                }
            }
        }
        for path in generated {
            let Some(name) = generated_name(path, roots) else {
                continue;
            };
            if let Some(first) = index.exported.get(&name) {
                if *first != *path {
                    index.record_shadowed(&name, path.clone());
                }
                continue;
            }
            match index.generated.get(&name) {
                Some(first) if *first != *path => index.record_shadowed(&name, path.clone()),
                Some(_) => {}
                None => {
                    index.generated.insert(name, path.clone());
                }
            }
        }
        index
    }

    fn record_shadowed(&mut self, name: &str, path: PathBuf) {
        let lost = self.shadowed.entry(name.to_string()).or_default();
        if !lost.contains(&path) {
            lost.push(path);
        }
    }

    pub fn counts(&self) -> Counts {
        Counts {
            names: self.exported.len() + self.generated.len(),
            exported: self.exported.len(),
            generated: self.generated.len(),
            adjacent: 0,
            shadowed: self.shadowed.len(),
        }
    }

    /// Names an earlier root (or generated file) hid, with the losers.
    pub fn shadowed(&self) -> &BTreeMap<String, Vec<PathBuf>> {
        &self.shadowed
    }

    pub fn is_shadowed(&self, name: &str) -> bool {
        normalize(name).is_some_and(|name| self.shadowed.contains_key(&name))
    }

    /// Resolve an include name. `quote_dir` is `Some(includer's directory)`
    /// for a quoted include: the compiler searches it before the roots.
    pub fn resolve(&self, name: &str, quote_dir: Option<&Path>) -> Option<Resolution> {
        if let Some(dir) = quote_dir {
            let candidate = dir.join(name);
            if let Ok(real) = candidate.canonicalize() {
                if real.is_file() && self.inside(&real, dir) {
                    return Some(Resolution {
                        kind: Kind::Adjacent,
                        path: real,
                    });
                }
            }
        }
        let name = normalize(name)?;
        if let Some(path) = self.exported.get(&name) {
            return Some(Resolution {
                kind: Kind::Exported,
                path: path.clone(),
            });
        }
        self.generated.get(&name).map(|path| Resolution {
            kind: Kind::Generated,
            path: path.clone(),
        })
    }

    /// A quoted include may name `..`; the compiler follows it from the
    /// includer, so the candidate is accepted when it lands inside one of the
    /// roots the index was given or inside the includer's own directory.
    fn inside(&self, candidate: &Path, quote_dir: &Path) -> bool {
        let Ok(real) = candidate.canonicalize() else {
            return false;
        };
        if quote_dir
            .canonicalize()
            .is_ok_and(|dir| real.starts_with(dir))
        {
            return true;
        }
        self.roots
            .iter()
            .any(|root| root.canonicalize().is_ok_and(|root| real.starts_with(root)))
    }

    pub fn summary(&self) -> String {
        let counts = self.counts();
        let mut out = format!(
            "hdrs index: {} root(s), {} name(s)\n  exported: {}\n  generated: {}\n  adjacent: {}\n  shadowed: {}\n",
            self.roots.len(),
            counts.names,
            counts.exported,
            counts.generated,
            counts.adjacent,
            counts.shadowed,
        );
        if !self.shadowed().is_empty() {
            out.push_str("shadowed names:\n");
            for (name, lost) in self.shadowed() {
                let winner = self.exported.get(name).or_else(|| self.generated.get(name));
                let winner = winner.map(|p| p.display().to_string()).unwrap_or_default();
                out.push_str(&format!("  {name}: {winner}"));
                for path in lost {
                    out.push_str(&format!(" (shadowed by {})", path.display()));
                }
                out.push('\n');
            }
        }
        out
    }
}

/// One compile edge: its source, the `-I` roots of the plan's flags, and the
/// plan's language name.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Edge {
    pub source: PathBuf,
    pub roots: Vec<PathBuf>,
    pub lang: String,
}

impl Edge {
    pub fn from_compile(compile: &hook::Compile) -> Edge {
        Edge {
            source: compile.source.clone(),
            roots: include_roots(&compile.flags),
            lang: compile.lang.clone(),
        }
    }
}

/// The `-I` search path, in plan order. Both `-Idir` and `-I dir` occur.
pub fn include_roots(flags: &[String]) -> Vec<PathBuf> {
    let mut roots = Vec::new();
    let mut flags = flags.iter();
    while let Some(flag) = flags.next() {
        if flag == "-I" {
            if let Some(dir) = flags.next() {
                roots.push(PathBuf::from(dir));
            }
        } else if let Some(dir) = flag.strip_prefix("-I") {
            if !dir.is_empty() {
                roots.push(PathBuf::from(dir));
            }
        }
    }
    roots
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Example {
    pub path: PathBuf,
    pub line: usize,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Missing {
    pub name: String,
    pub sites: usize,
    pub example: Example,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct DeadRoot {
    pub dir: PathBuf,
    pub source: PathBuf,
}

#[derive(Clone, Debug, Default)]
pub struct Report {
    pub edges: usize,
    pub sites: usize,
    pub resolved: usize,
    pub generated: usize,
    pub adjacent: usize,
    pub fallback: usize,
    pub shadowed_names: BTreeSet<String>,
    pub missing: Vec<Missing>,
    pub dead_roots: Vec<DeadRoot>,
}

impl Report {
    pub fn render(&self) -> String {
        let unresolved_sites: usize = self.missing.iter().map(|m| m.sites).sum();
        let mut out = format!(
            "preflight: {} compile edge(s), {} include site(s)\n  resolved: {}\n  generated: {}\n  adjacent: {}\n  fallback: {}\n  shadowed: {} name(s)\n  unresolved: {} name(s), {} site(s)\n",
            self.edges,
            self.sites,
            self.resolved,
            self.generated,
            self.adjacent,
            self.fallback,
            self.shadowed_names.len(),
            self.missing.len(),
            unresolved_sites,
        );
        for missing in &self.missing {
            out.push_str(&format!(
                "unresolved: {} ({} site(s), first at {}:{})\n",
                missing.name,
                missing.sites,
                missing.example.path.display(),
                missing.example.line,
            ));
        }
        for dead in &self.dead_roots {
            out.push_str(&format!(
                "dead -I: {} (first used by {})\n",
                dead.dir.display(),
                dead.source.display(),
            ));
        }
        out
    }

    /// `--strict`'s one error, or `None` when the report is clean.
    pub fn strict_error(&self) -> Option<String> {
        if self.missing.is_empty() && self.dead_roots.is_empty() {
            return None;
        }
        let sites: usize = self.missing.iter().map(|m| m.sites).sum();
        Some(format!(
            "error: E-MISSING-HEADER: preflight: {} unresolved include name(s) in {} site(s); {} -I director{} not found",
            self.missing.len(),
            sites,
            self.dead_roots.len(),
            if self.dead_roots.len() == 1 { "y" } else { "ies" },
        ))
    }
}

#[derive(Clone, Debug)]
struct Site {
    name: String,
    line: usize,
    quoted: bool,
}

/// Resolve the include closure of every edge and aggregate one report.
pub fn preflight(edges: &[Edge], generated: &[PathBuf]) -> Report {
    let mut report = Report {
        edges: edges.len(),
        ..Report::default()
    };
    let mut indexes: HashMap<Vec<PathBuf>, Rc<Index>> = HashMap::new();
    let mut parsed: HashMap<PathBuf, Rc<Vec<Site>>> = HashMap::new();
    let mut missing: BTreeMap<String, (usize, Example)> = BTreeMap::new();
    let mut dead: BTreeMap<PathBuf, PathBuf> = BTreeMap::new();

    for edge in edges {
        for dir in &edge.roots {
            if !dir.is_dir() {
                dead.entry(dir.clone())
                    .or_insert_with(|| edge.source.clone());
            }
        }
        let index = indexes
            .entry(edge.roots.clone())
            .or_insert_with(|| Rc::new(Index::new(&edge.roots, generated)))
            .clone();
        let mut queue: VecDeque<(PathBuf, usize)> = VecDeque::new();
        let mut visited: HashSet<PathBuf> = HashSet::new();
        queue.push_back((edge.source.clone(), 0));
        while let Some((path, depth)) = queue.pop_front() {
            if depth > MAX_INCLUDE_DEPTH || !visited.insert(path.clone()) {
                continue;
            }
            let Some(text) = read_text(&path) else {
                continue;
            };
            let sites = parsed
                .entry(path.clone())
                .or_insert_with(|| Rc::new(parse_sites(&text)))
                .clone();
            for site in sites.iter() {
                report.sites += 1;
                if index.is_shadowed(&site.name) {
                    report.shadowed_names.insert(site.name.clone());
                }
                let quote_dir = site.quoted.then(|| path.parent()).flatten();
                match index.resolve(&site.name, quote_dir) {
                    Some(found) => {
                        match found.kind {
                            Kind::Exported => report.resolved += 1,
                            Kind::Generated => report.generated += 1,
                            Kind::Adjacent => report.adjacent += 1,
                        }
                        queue.push_back((found.path, depth + 1));
                    }
                    None => {
                        if fallback_header(&site.name) {
                            report.fallback += 1;
                        } else {
                            let entry = missing.entry(site.name.clone()).or_insert((
                                0,
                                Example {
                                    path: path.clone(),
                                    line: site.line,
                                },
                            ));
                            entry.0 += 1;
                        }
                    }
                }
            }
        }
    }

    report.missing = missing
        .into_iter()
        .map(|(name, (sites, example))| Missing {
            name,
            sites,
            example,
        })
        .collect();
    report.dead_roots = dead
        .into_iter()
        .map(|(dir, source)| DeadRoot { dir, source })
        .collect();
    report
}

fn walk(root: &Path, dir: &Path, depth: usize, out: &mut Vec<(String, PathBuf)>) {
    if depth > MAX_WALK_DEPTH {
        return;
    }
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    let mut entries: Vec<_> = entries.filter_map(Result::ok).collect();
    entries.sort_by_key(|entry| entry.file_name());
    for entry in entries {
        if entry.file_name().to_string_lossy().starts_with('.') {
            continue;
        }
        let Ok(kind) = entry.file_type() else {
            continue;
        };
        if kind.is_symlink() {
            continue;
        }
        let path = entry.path();
        if kind.is_dir() {
            walk(root, &path, depth + 1, out);
        } else if kind.is_file() && is_header(&path) {
            if let Ok(relative) = path.strip_prefix(root) {
                out.push((name_of(relative), path));
            }
        }
    }
}

fn is_header(path: &Path) -> bool {
    path.extension()
        .and_then(|extension| extension.to_str())
        .is_some_and(|extension| HEADER_SUFFIXES.contains(&extension))
}

fn name_of(relative: &Path) -> String {
    relative
        .components()
        .filter_map(|component| match component {
            Component::Normal(part) => Some(part.to_string_lossy().into_owned()),
            _ => None,
        })
        .collect::<Vec<_>>()
        .join("/")
}

fn generated_name(path: &Path, roots: &[PathBuf]) -> Option<String> {
    for root in roots {
        if let Ok(relative) = path.strip_prefix(root) {
            return Some(name_of(relative));
        }
    }
    path.file_name()
        .and_then(|name| name.to_str())
        .map(str::to_string)
}

fn normalize(name: &str) -> Option<String> {
    let mut parts: Vec<&str> = Vec::new();
    for part in name.split('/') {
        match part {
            "" | "." => {}
            ".." => {
                parts.pop()?;
            }
            part => parts.push(part),
        }
    }
    if parts.is_empty() {
        None
    } else {
        Some(parts.join("/"))
    }
}

fn parse_sites(text: &str) -> Vec<Site> {
    text.lines()
        .enumerate()
        .filter_map(|(index, line)| parse_line(line, index + 1))
        .collect()
}

fn parse_line(line: &str, number: usize) -> Option<Site> {
    let trimmed = line.trim_start();
    let rest = match trimmed.strip_prefix(".include") {
        Some(rest) if rest.starts_with([' ', '\t', '"', '<']) => rest,
        _ => {
            let rest = trimmed.strip_prefix('#')?.trim_start();
            let rest = rest
                .strip_prefix("include")
                .or_else(|| rest.strip_prefix("import"))?;
            if !rest.starts_with([' ', '\t', '<', '"']) {
                return None;
            }
            rest
        }
    };
    let (name, quoted) = delimited(rest)?;
    Some(Site {
        name,
        line: number,
        quoted,
    })
}

fn delimited(rest: &str) -> Option<(String, bool)> {
    let rest = rest.trim_start();
    let close = match rest.chars().next()? {
        '<' => '>',
        '"' => '"',
        _ => return None,
    };
    let quoted = close == '"';
    let end = rest[1..].find(close)?;
    let name = rest[1..1 + end].trim();
    if name.is_empty() {
        None
    } else {
        Some((name.to_string(), quoted))
    }
}

fn read_text(path: &Path) -> Option<String> {
    let metadata = fs::metadata(path).ok()?;
    if !metadata.is_file() || metadata.len() > MAX_FILE_BYTES {
        return None;
    }
    let bytes = fs::read(path).ok()?;
    Some(String::from_utf8_lossy(&bytes).into_owned())
}

/// A header the compiler finds on its own default search path, after the
/// edge's own roots failed. Not recursed into: system headers are plumbing,
/// not the export set this report is about.
fn fallback_header(name: &str) -> bool {
    if !name.contains('/') && FREESTANDING_HEADERS.contains(&name) {
        return true;
    }
    HOST_INCLUDE_DIRS
        .iter()
        .any(|dir| Path::new(dir).join(name).is_file())
}

/// `rv hdrs --root <dir> [--root <dir> ...] [--generated <path> ...]`.
pub fn run(args: &[String]) -> Result<(), String> {
    let mut roots: Vec<PathBuf> = Vec::new();
    let mut generated: Vec<PathBuf> = Vec::new();
    let mut args = args.iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--root" => {
                let dir = args.next().ok_or_else(|| {
                    String::from("error: E-CONFIG: hdrs: --root needs a directory")
                })?;
                roots.push(PathBuf::from(dir));
            }
            "--generated" => {
                let path = args.next().ok_or_else(|| {
                    String::from("error: E-CONFIG: hdrs: --generated needs a path")
                })?;
                generated.push(PathBuf::from(path));
            }
            other => return Err(format!("error: E-CONFIG: hdrs: unknown argument '{other}'")),
        }
    }
    if roots.is_empty() {
        return Err(String::from(
            "error: E-CONFIG: hdrs needs at least one --root <dir>",
        ));
    }
    for root in &roots {
        if !root.is_dir() {
            return Err(format!(
                "error: E-CONFIG: hdrs: root {} is not a directory",
                root.display()
            ));
        }
    }
    let index = Index::new(&roots, &generated);
    print!("{}", index.summary());
    Ok(())
}

/// `rv preflight <plan.json> [--strict]`.
pub fn preflight_run(args: &[String]) -> Result<(), String> {
    let mut plan_path: Option<PathBuf> = None;
    let mut strict = false;
    for arg in args {
        match arg.as_str() {
            "--strict" => strict = true,
            other if other.starts_with('-') => {
                return Err(format!(
                    "error: E-CONFIG: preflight: unknown argument '{other}'"
                ))
            }
            other if plan_path.is_none() => plan_path = Some(PathBuf::from(other)),
            other => {
                return Err(format!(
                    "error: E-CONFIG: preflight: unexpected argument '{other}'"
                ))
            }
        }
    }
    let plan_path =
        plan_path.ok_or_else(|| String::from("error: E-CONFIG: preflight needs a plan.json"))?;
    let plan = load_plan(&plan_path)?;
    let generated: Vec<PathBuf> = plan
        .generate
        .iter()
        .flat_map(|generate| generate.outputs.iter().cloned())
        .collect();
    let edges: Vec<Edge> = plan.compile.iter().map(Edge::from_compile).collect();
    let report = preflight(&edges, &generated);
    print!("{}", report.render());
    if strict {
        if let Some(message) = report.strict_error() {
            return Err(message);
        }
    }
    Ok(())
}

fn load_plan(path: &Path) -> Result<hook::Plan, String> {
    let bytes = fs::read(path)
        .map_err(|e| format!("error: E-HOOK-PLAN: preflight: {}: {e}", path.display()))?;
    let plan: hook::Plan = serde_json::from_slice(&bytes)
        .map_err(|e| format!("error: E-HOOK-PLAN: preflight: {}: {e}", path.display()))?;
    if plan.version != hook::CONTRACT {
        return Err(format!(
            "error: E-HOOK-PLAN: preflight: {}: plan version {} is not contract version {}",
            path.display(),
            plan.version,
            hook::CONTRACT
        ));
    }
    Ok(plan)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    use std::time::{SystemTime, UNIX_EPOCH};

    static NEXT: AtomicUsize = AtomicUsize::new(0);

    struct Fixture {
        dir: PathBuf,
    }

    impl Fixture {
        fn new(label: &str) -> Fixture {
            let unique = NEXT.fetch_add(1, Ordering::Relaxed);
            let nanos = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap()
                .as_nanos();
            let dir = std::env::temp_dir().join(format!(
                "rv-hdrs-{label}-{}-{nanos}-{unique}",
                std::process::id()
            ));
            fs::create_dir_all(&dir).unwrap();
            Fixture { dir }
        }

        fn dir(&self, relative: &str) -> PathBuf {
            let path = self.dir.join(relative);
            fs::create_dir_all(&path).unwrap();
            path
        }

        fn file(&self, relative: &str, text: &str) -> PathBuf {
            let path = self.dir.join(relative);
            if let Some(parent) = path.parent() {
                fs::create_dir_all(parent).unwrap();
            }
            fs::write(&path, text).unwrap();
            path
        }
    }

    fn edge(source: PathBuf, roots: Vec<PathBuf>, lang: &str) -> Edge {
        Edge {
            source,
            roots,
            lang: lang.to_string(),
        }
    }

    #[test]
    fn quoted_include_prefers_includer_directory() {
        let fixture = Fixture::new("quoted");
        let root = fixture.dir("inc");
        let source_dir = fixture.dir("src");
        let root_pick = fixture.file("inc/pick.h", "#define WHERE 2\n");
        let local_pick = fixture.file("src/pick.h", "#define WHERE 1\n");
        fixture.file("inc/only.h", "#include <pick.h>\n");
        let main = fixture.file("src/main.c", "#include \"pick.h\"\n#include <only.h>\n");

        let index = Index::new(std::slice::from_ref(&root), &[]);
        let quoted = index.resolve("pick.h", Some(&source_dir)).unwrap();
        assert_eq!(quoted.kind, Kind::Adjacent);
        // The resolver answers with the real path; /var is a symlink to
        // /private/var on macOS, so the fixture's own spelling differs.
        assert_eq!(quoted.path, fs::canonicalize(&local_pick).unwrap());
        let angled = index.resolve("pick.h", None).unwrap();
        assert_eq!(angled.kind, Kind::Exported);
        assert_eq!(angled.path, root_pick);

        let report = preflight(&[edge(main, vec![root], "c")], &[]);
        assert_eq!(report.sites, 3);
        assert_eq!(report.adjacent, 1);
        assert_eq!(report.resolved, 2);
        assert!(report.missing.is_empty());
        assert!(report.strict_error().is_none());
    }

    #[test]
    fn a_quoted_include_may_climb_out_of_its_directory() {
        let fixture = Fixture::new("dotdot");
        let root = fixture.dir("src");
        let target = fixture.file("src/bsd/sys/fsevents.h", "#define FSEVENTS 1\n");
        let main = fixture.file(
            "src/security/mac_vfs_subr.c",
            "#include \"../bsd/sys/fsevents.h\"\n",
        );

        let index = Index::new(std::slice::from_ref(&root), &[]);
        let resolved = index
            .resolve("../bsd/sys/fsevents.h", main.parent())
            .expect("the include climbs into src/bsd/sys");
        assert_eq!(resolved.kind, Kind::Adjacent);
        assert_eq!(resolved.path, fs::canonicalize(&target).unwrap());

        let report = preflight(&[edge(main, vec![root], "c")], &[]);
        assert_eq!(report.adjacent, 1);
        assert!(report.missing.is_empty());
    }

    #[test]
    fn a_quoted_climb_outside_the_roots_is_not_followed() {
        let fixture = Fixture::new("escape");
        let root = fixture.dir("src");
        fixture.file("outside/secret.h", "#define SECRET 1\n");
        let main = fixture.file("src/main.c", "#include \"../outside/secret.h\"\n");

        let index = Index::new(&[root], &[]);
        assert!(index
            .resolve("../outside/secret.h", main.parent())
            .is_none());
    }

    #[test]
    fn second_root_with_the_same_name_is_shadowed() {
        let fixture = Fixture::new("shadowed");
        let first = fixture.dir("first");
        let second = fixture.dir("second");
        let winner = fixture.file("first/dup.h", "#define FIRST 1\n");
        let loser = fixture.file("second/dup.h", "#define SECOND 1\n");
        let main = fixture.file("src/main.c", "#include <dup.h>\n");

        let index = Index::new(&[first.clone(), second.clone()], &[]);
        assert_eq!(index.counts().exported, 1);
        assert_eq!(index.counts().shadowed, 1);
        assert_eq!(index.shadowed().get("dup.h"), Some(&vec![loser.clone()]));
        let resolved = index.resolve("dup.h", None).unwrap();
        assert_eq!(resolved.kind, Kind::Exported);
        assert_eq!(resolved.path, winner);

        let report = preflight(&[edge(main, vec![first, second], "c")], &[]);
        assert_eq!(report.resolved, 1);
        assert_eq!(
            report.shadowed_names.iter().next().map(String::as_str),
            Some("dup.h")
        );
    }

    #[test]
    fn unresolved_include_reports_every_site() {
        let fixture = Fixture::new("missing");
        let root = fixture.dir("inc");
        let main = fixture.file(
            "src/main.c",
            "#include \"use.h\"\n#include <missing.h>\n#include <missing.h>\n",
        );
        fixture.file("src/use.h", "#include <missing.h>\n");

        let report = preflight(&[edge(main.clone(), vec![root], "c")], &[]);
        assert_eq!(report.sites, 4);
        assert_eq!(report.resolved, 0);
        assert_eq!(report.adjacent, 1);
        assert_eq!(report.missing.len(), 1);
        let missing = &report.missing[0];
        assert_eq!(missing.name, "missing.h");
        assert_eq!(missing.sites, 3);
        assert_eq!(missing.example.path, main);
        assert_eq!(missing.example.line, 2);
        assert!(report
            .strict_error()
            .unwrap()
            .starts_with("error: E-MISSING-HEADER"));
    }

    #[test]
    fn include_cycle_terminates() {
        let fixture = Fixture::new("cycle");
        let root = fixture.dir("inc");
        let main = fixture.file("src/main.c", "#include \"a.h\"\n");
        fixture.file("src/a.h", "#include \"b.h\"\n");
        fixture.file("src/b.h", "#include \"a.h\"\n");

        let report = preflight(&[edge(main, vec![root], "c")], &[]);
        assert_eq!(report.sites, 3);
        assert_eq!(report.adjacent, 3);
        assert_eq!(report.resolved, 0);
        assert!(report.missing.is_empty());
    }

    #[test]
    fn assembler_dot_include_is_resolved() {
        let fixture = Fixture::new("asm");
        let root = fixture.dir("inc");
        let source = fixture.file("src/boot.s", ".include \"defs.s\"\n");
        fixture.file("src/defs.s", "#define NOTHING 1\n");

        let report = preflight(&[edge(source, vec![root], "assembler")], &[]);
        assert_eq!(report.sites, 1);
        assert_eq!(report.adjacent, 1);
        assert!(report.missing.is_empty());
    }

    #[test]
    fn missing_include_directory_is_its_own_line() {
        let fixture = Fixture::new("deadroot");
        let source = fixture.file("src/main.c", "int nothing;\n");
        let dead = fixture.dir("gone");
        fs::remove_dir(&dead).unwrap();
        assert!(!dead.exists());

        let report = preflight(&[edge(source.clone(), vec![dead.clone()], "c")], &[]);
        assert_eq!(report.sites, 0);
        assert_eq!(report.dead_roots, vec![DeadRoot { dir: dead, source }]);
        let rendered = report.render();
        assert!(rendered.contains("dead -I: "));
        assert!(report
            .strict_error()
            .unwrap()
            .starts_with("error: E-MISSING-HEADER"));
    }

    #[test]
    fn generated_outputs_are_indexed_by_name() {
        let fixture = Fixture::new("generated");
        let root = fixture.dir("inc");
        fixture.file("inc/real.h", "#define REAL 1\n");
        let generated = root.join("gen/features.h");

        let index = Index::new(
            std::slice::from_ref(&root),
            std::slice::from_ref(&generated),
        );
        let resolved = index.resolve("gen/features.h", None).unwrap();
        assert_eq!(resolved.kind, Kind::Generated);
        assert_eq!(resolved.path, generated);
        assert_eq!(index.counts().generated, 1);
        assert_eq!(index.counts().exported, 1);
    }

    #[test]
    fn include_flags_read_both_spellings() {
        let flags = vec![
            String::from("-DFOO"),
            String::from("-I"),
            String::from("/one"),
            String::from("-I/two"),
            String::from("-I"),
        ];
        assert_eq!(
            include_roots(&flags),
            vec![PathBuf::from("/one"), PathBuf::from("/two")]
        );
    }
}
