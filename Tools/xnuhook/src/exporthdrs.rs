// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The exported-header layout (`EXPORT_HDRS`), the step `<string.h>` needs.
//! `makedefs/MakeInc.rule` copies every header a directory lists in
//! `EXPORT_MI_LIST` from `<source>/<name>` to
//! `<out>/EXPORT_HDRS/<component>/<EXPORT_MI_DIR>/<name>`, so that
//! `-I<out>/EXPORT_HDRS/<component>` answers `<string.h>` with
//! `osfmk/libsa/string.h`. Only the directories named in `DIRS` are laid
//! out: their Makefiles are evaluated here, and a construct the evaluator
//! does not model is refused rather than expanded to nothing (README.md).
//! `EXTRA_MI` adds the headers the kernel build needs that no Makefile in
//! `DIRS` exports.

use crate::Generate;
use std::collections::BTreeMap;
use std::path::Path;

/// The source directories whose exports the plan lays out. `osfmk/libsa` is
/// the first: `libkern/mkext.c`, the first file to compile, stops at
/// `string.h` without it. `bsd/sys` is the second: `osfmk/libsa/string.h`
/// includes `<sys/cdefs.h>` and `<sys/types.h>`, so no osfmk source compiles
/// until that directory is laid out. `security` is the third: the component's
/// own `Makefile` exports `PRIVATE_KERNELFILES` (`_label.h`, `mac.h` and five
/// more) with `EXPORT_MI_DIR = security`, and osfmk's `kern/` sources include
/// `<security/mac.h>`. Two more the compile step asked for next are
/// `osfmk/mach` and `osfmk/machine`: `<mach/mach_types.h>` and
/// `<machine/trap.h>` are holes otherwise, and each lands at its own include
/// name through `EXPORT_MI_DIR`. `osfmk/kern` is the sixth: `<kern/priority_queue.h>`
/// and `<kern/debug.h>` are what libkern's lock and analytics sources include,
/// and its `EXPORT_MI_LIST` runs `patsubst` over `$(TIGHTBEAM_MODULES)`, which
/// the evaluator models as make does — empty in the kernel's context, so the
/// list is the directory's own.
pub const DIRS: &[&str] = &[
    "osfmk/libsa",
    "bsd/sys",
    "security",
    "osfmk/mach",
    "osfmk/machine",
    "osfmk/kern",
    // `san/Makefile:13` lists `memory` under `EXPINC_SUBDIRS`, and that
    // `Makefile` exports `kasan.h` and its neighbours at `EXPORT_MI_DIR = san`
    // — the `<san/kasan.h>` that `osfmk/kern/thread.h:139` includes.
    "san/memory",
    "san/coverage",
    // `bsd/skywalk/Makefile:9` lists six subdirectories under
    // `INSTINC_SUBDIRS`, and each subdirectory's `Makefile` exports its own
    // headers at the same `EXPORT_MI_DIR = skywalk`, so they all land flat in
    // `EXPORT_HDRS/bsd/skywalk/` — the layout `<skywalk/os_channel.h>`
    // (`bsd/skywalk/os_skywalk.h:33`) and `<skywalk/os_nexus.h>` ask for.
    "bsd/skywalk",
    "bsd/skywalk/core",
    "bsd/skywalk/channel",
    "bsd/skywalk/mem",
    "bsd/skywalk/nexus",
    "bsd/skywalk/packet",
    "bsd/skywalk/namespace",
];

/// Headers the kernel build needs that no Makefile under `DIRS` exports.
/// `osfmk/libsa/Makefile` lists `string.h` alone, but byacc's skeleton
/// includes `<stdlib.h>` for the `malloc`, `realloc` and `free` it calls, and
/// `osfmk/libsa/stdlib.h` is where the kernel declares them. The vendored
/// tree stays pristine, so the layout carries that header here instead.
pub const EXTRA_MI: &[(&str, &str)] = &[("osfmk/libsa", "stdlib.h")];

/// The values the Makefiles under `DIRS` test that a request supplies or
/// that XNU's own `makedefs/MakeInc.cmd` fixes for a macOS-family build.
fn seeds(arch: &str) -> BTreeMap<String, String> {
    let mut seeds = BTreeMap::new();
    seeds.insert(String::from("PLATFORM"), String::from("MacOSX"));
    seeds.insert(
        String::from("SUPPORTED_EMBEDDED_PLATFORMS"),
        String::from("iPhoneOS iPhoneOSNano tvOS AppleTVOS WatchOS XROS BridgeOS"),
    );
    seeds.insert(
        String::from("SUPPORTED_SIMULATOR_PLATFORMS"),
        String::from("iPhoneSimulator tvSimulator WatchSimulator"),
    );
    seeds.insert(String::from("CURRENT_ARCH_CONFIG"), arch.to_string());
    seeds
}

/// XNU's `CURRENT_ARCH_CONFIG` for a target name: `arm64-ravynos` is
/// `ARM64` and `x86_64-ravynos` is `x86_64`, the spellings XNU's Makefiles
/// filter on.
fn arch_config(target: &str) -> String {
    match target.split('-').next().unwrap_or(target) {
        "arm64" => String::from("ARM64"),
        machine => machine.to_string(),
    }
}

/// The plan's export edges, one per exported header, for the `DIRS`.
pub fn plan(src: &Path, out: &Path, hook: &Path, target: &str) -> Result<Vec<Generate>, String> {
    let mut edges = Vec::new();
    let seeds = seeds(&arch_config(target));
    for dir in DIRS {
        let makefile = src.join(dir).join("Makefile");
        let component = dir
            .split('/')
            .next()
            .ok_or("E-HOOK-EXPORT: a directory in DIRS names no component")?;
        for (subdir, names) in evaluate(&makefile, &seeds)?.copied {
            for name in names {
                let from = src.join(dir).join(&name);
                if !from.is_file() {
                    return Err(format!(
                        "E-HOOK-EXPORT: {} lists {name}, which {} does not hold",
                        makefile.display(),
                        from.display()
                    ));
                }
                let mut to = out.join("EXPORT_HDRS").join(component);
                if !subdir.is_empty() {
                    to = to.join(&subdir);
                }
                let to = to.join(&name);
                edges.push(Generate {
                    outputs: vec![to.clone()],
                    inputs: vec![from.clone(), makefile.clone()],
                    argv: vec![
                        hook.display().to_string(),
                        String::from("--export"),
                        from.display().to_string(),
                        to.display().to_string(),
                    ],
                });
            }
        }
    }
    edges.sort_by(|a, b| a.outputs.cmp(&b.outputs));
    for (dir, name) in EXTRA_MI {
        let component = dir
            .split('/')
            .next()
            .ok_or("E-HOOK-EXPORT: a directory in EXTRA_MI names no component")?;
        let from = src.join(dir).join(name);
        if !from.is_file() {
            return Err(format!(
                "E-HOOK-EXPORT: EXTRA_MI names {dir}/{name}, which {} does not hold",
                from.display()
            ));
        }
        let to = out.join("EXPORT_HDRS").join(component).join(name);
        if edges.iter().any(|edge| edge.outputs == [to.clone()]) {
            continue;
        }
        edges.push(Generate {
            outputs: vec![to.clone()],
            inputs: vec![from.clone()],
            argv: vec![
                hook.display().to_string(),
                String::from("--export"),
                from.display().to_string(),
                to.display().to_string(),
            ],
        });
    }
    edges.sort_by(|a, b| a.outputs.cmp(&b.outputs));
    Ok(edges)
}

/// The exported headers no Makefile under `DIRS` holds, as paths relative to
/// `EXPORT_HDRS` (`bsd/sys/syscall.h`): a generator owns them, and the
/// pristine tree is right not to have them, so no copy edge may name them.
/// `bsd/sys` lists `syscall.h` and `sysproto.h` this way; the syscalls step
/// is what will write them.
#[allow(dead_code)] // the system-call step is what consumes this list
pub fn generated_exports(src: &Path, target: &str) -> Result<Vec<String>, String> {
    let seeds = seeds(&arch_config(target));
    let mut out = Vec::new();
    for dir in DIRS {
        let makefile = src.join(dir).join("Makefile");
        let component = dir
            .split('/')
            .next()
            .ok_or("E-HOOK-EXPORT: a directory in DIRS names no component")?;
        for (subdir, name) in evaluate(&makefile, &seeds)?.generated {
            out.push(if subdir.is_empty() {
                format!("{component}/{name}")
            } else {
                format!("{component}/{subdir}/{name}")
            });
        }
    }
    out.sort();
    out.dedup();
    Ok(out)
}

/// `xnuhook --export`: copy one exported header into the layout.
pub fn export(from: &Path, to: &Path) -> Result<(), String> {
    std::fs::copy(from, to).map(|_| ()).map_err(|e| {
        format!(
            "E-HOOK-EXPORT: cannot copy {} to {}: {e}",
            from.display(),
            to.display()
        )
    })
}

/// The exports one Makefile declares, for the machine independent
/// (`EXPORT_MI_*`) and machine dependent (`EXPORT_MD_*`) lists alike.
/// `EXPORT_MI_GEN_LIST` names headers a generator writes rather than the
/// tree: they are kept apart here, because the vendored tree does not hold
/// them and a copy edge would fail on a file that is not meant to exist.
struct Exports {
    copied: Vec<(String, Vec<String>)>,
    generated: Vec<(String, String)>,
}

fn evaluate(makefile: &Path, seeds: &BTreeMap<String, String>) -> Result<Exports, String> {
    let text = std::fs::read_to_string(makefile)
        .map_err(|e| format!("E-HOOK-EXPORT: cannot read {}: {e}", makefile.display()))?;
    let vars = assignments(makefile, &text, seeds)?;
    let mut copied = Vec::new();
    let mut generated = Vec::new();
    for (dir_var, list_var, gen_var) in [
        ("EXPORT_MI_DIR", "EXPORT_MI_LIST", "EXPORT_MI_GEN_LIST"),
        ("EXPORT_MD_DIR", "EXPORT_MD_LIST", "EXPORT_MD_GEN_LIST"),
    ] {
        let subdir = lookup(&vars, dir_var, makefile)?;
        let subdir = subdir.trim().to_string();
        let made = words(&lookup(&vars, gen_var, makefile)?);
        for name in &made {
            generated.push((subdir.clone(), name.clone()));
        }
        let names: Vec<String> = words(&lookup(&vars, list_var, makefile)?)
            .into_iter()
            .filter(|name| !made.contains(name))
            .collect();
        if names.is_empty() {
            continue;
        }
        copied.push((subdir, names));
    }
    Ok(Exports { copied, generated })
}

/// One conditional level: whether it is active, whether a branch was taken,
/// and whether `else` has been seen.
struct Level {
    active: bool,
    taken: bool,
    else_seen: bool,
}

/// Read the Makefile into its variable values, the way `make` would, for
/// the subset XNU writes its export lists in: `=`, `:=`, `?=` and `+=`,
/// `export`, continuations, comments, and `ifeq`/`ifneq`/`ifdef`/`ifndef`/
/// `else`/`endif`. `include` of `makedefs/MakeInc.*` is skipped: that is
/// the Darwin build scaffolding, not the directory's own lists. A rule
/// (target line and its tab-indented recipe) is skipped too: a recipe runs
/// in the shell and sets no make variable, so it cannot change an export
/// list. A tab line with no rule above it is still refused.
fn assignments(
    makefile: &Path,
    text: &str,
    seeds: &BTreeMap<String, String>,
) -> Result<BTreeMap<String, String>, String> {
    let mut vars = seeds.clone();
    let mut levels: Vec<Level> = Vec::new();
    let mut in_rule = false;
    for line in logical_lines(text) {
        let line = strip_comment(&line);
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let active = levels.iter().all(|l| l.active);
        let recipe = line.starts_with('\t');
        if !recipe {
            in_rule = false;
        }
        let directive = trimmed.split_whitespace().next().unwrap_or_default();
        match directive {
            "ifeq" | "ifneq" | "ifdef" | "ifndef" => {
                let rest = trimmed.strip_prefix(directive).unwrap_or_default();
                let holds = if active {
                    condition(&vars, directive, rest, makefile)?
                } else {
                    false
                };
                levels.push(Level {
                    active: holds,
                    taken: holds,
                    else_seen: false,
                });
                continue;
            }
            "else" if trimmed == "else" => {
                let level = levels.last_mut().ok_or_else(|| refuse(makefile, trimmed))?;
                if level.else_seen {
                    return Err(refuse(makefile, trimmed));
                }
                level.else_seen = true;
                level.active = !level.taken;
                level.taken = true;
                continue;
            }
            "endif" if trimmed == "endif" => {
                if levels.pop().is_none() {
                    return Err(refuse(makefile, trimmed));
                }
                continue;
            }
            "include" | "-include" => {
                let rest = trimmed.strip_prefix(directive).unwrap_or_default().trim();
                if active && !is_makedefs(&vars, rest, makefile)? {
                    return Err(refuse(makefile, trimmed));
                }
                continue;
            }
            _ => {}
        }
        if !active {
            continue;
        }
        if recipe {
            if !in_rule {
                return Err(refuse(makefile, &line));
            }
            continue;
        }
        let statement = trimmed.strip_prefix("export ").unwrap_or(trimmed);
        let Some((name, operator, value)) = split_assignment(statement) else {
            if is_rule(trimmed) {
                in_rule = true;
                continue;
            }
            // `$(eval $(call san_symbolset_template,…))` and its siblings
            // (`san/memory/Makefile`) expand `define`s whose bodies are only
            // build rules — a symbol set and a kext destination root — and no
            // export list reads them.
            if trimmed.starts_with("$(eval $(call san_") {
                continue;
            }
            return Err(refuse(makefile, trimmed));
        };
        match operator {
            "=" => {
                vars.insert(name.to_string(), value.to_string());
            }
            ":=" => {
                let value = expand(&vars, value, makefile)?;
                vars.insert(name.to_string(), value);
            }
            "?=" => {
                vars.entry(name.to_string())
                    .or_insert_with(|| value.to_string());
            }
            "+=" => {
                let value = match vars.get(name) {
                    Some(old) if !old.is_empty() => format!("{old} {value}"),
                    _ => value.to_string(),
                };
                vars.insert(name.to_string(), value);
            }
            _ => return Err(refuse(makefile, trimmed)),
        }
    }
    if !levels.is_empty() {
        return Err(format!(
            "E-HOOK-EXPORT: {}: a conditional is not closed with endif",
            makefile.display()
        ));
    }
    Ok(vars)
}

/// `include $(MakeInc_cmd)` and its four siblings: the makedefs the Darwin
/// build passes in, which this evaluator replaces with `seeds`. `MakeInc.san`
/// is the sanitizer one (`san/memory/Makefile`): it defines build rules and
/// flag variables, and no export list reads it.
fn is_makedefs(
    vars: &BTreeMap<String, String>,
    rest: &str,
    makefile: &Path,
) -> Result<bool, String> {
    let path = expand(vars, rest, makefile)?;
    Ok([
        "makedefs/MakeInc.cmd",
        "makedefs/MakeInc.def",
        "makedefs/MakeInc.rule",
        "makedefs/MakeInc.dir",
        "makedefs/MakeInc.san",
    ]
    .iter()
    .any(|file| path.trim().ends_with(file)))
}

fn split_assignment(statement: &str) -> Option<(&str, &str, &str)> {
    let name_end =
        statement.find(|c: char| !(c.is_ascii_alphanumeric() || c == '_' || c == '.'))?;
    if name_end == 0 {
        return None;
    }
    let (name, rest) = statement.split_at(name_end);
    let rest = rest.trim_start();
    for operator in [":=", "+=", "?=", "="] {
        if let Some(value) = rest.strip_prefix(operator) {
            return Some((name, operator, value.trim()));
        }
    }
    None
}

fn condition(
    vars: &BTreeMap<String, String>,
    directive: &str,
    rest: &str,
    makefile: &Path,
) -> Result<bool, String> {
    let rest = rest.trim();
    match directive {
        "ifdef" | "ifndef" => {
            let value = lookup(vars, rest, makefile)?;
            let defined = !words(&value).is_empty();
            Ok(defined == (directive == "ifdef"))
        }
        _ => {
            let inner = rest
                .strip_prefix('(')
                .and_then(|r| r.strip_suffix(')'))
                .ok_or_else(|| refuse(makefile, rest))?;
            let (left, right) =
                split_top_level(inner, ',').ok_or_else(|| refuse(makefile, rest))?;
            let equal = expand(vars, left, makefile)? == expand(vars, right, makefile)?;
            Ok(equal == (directive == "ifeq"))
        }
    }
}

fn split_top_level(text: &str, separator: char) -> Option<(&str, &str)> {
    let mut level = 0usize;
    for (i, c) in text.char_indices() {
        match c {
            '(' | '{' => level += 1,
            ')' | '}' => level = level.saturating_sub(1),
            c if c == separator && level == 0 => return Some((&text[..i], &text[i + 1..])),
            _ => {}
        }
    }
    None
}

/// The Makefile's lines with `\` continuations joined, as make reads them.
fn logical_lines(text: &str) -> Vec<String> {
    let mut lines = Vec::new();
    let mut pending: Option<String> = None;
    for raw in text.split('\n') {
        let continued = raw.ends_with('\\');
        let chunk = if continued {
            &raw[..raw.len() - 1]
        } else {
            raw
        };
        match &mut pending {
            Some(line) => line.push_str(chunk),
            None => pending = Some(chunk.to_string()),
        }
        if !continued {
            lines.push(pending.take().unwrap_or_default());
        }
    }
    if let Some(line) = pending {
        lines.push(line);
    }
    lines
}

/// A `#` at the start of a line or after whitespace starts a comment.
fn strip_comment(line: &str) -> String {
    let bytes = line.as_bytes();
    for (i, c) in line.char_indices() {
        if c == '#' && (i == 0 || bytes[i - 1].is_ascii_whitespace()) {
            return line[..i].to_string();
        }
    }
    line.to_string()
}

fn lookup(vars: &BTreeMap<String, String>, name: &str, makefile: &Path) -> Result<String, String> {
    match vars.get(name) {
        Some(_) => expand(vars, &format!("$({name})"), makefile),
        None => Ok(String::new()),
    }
}

fn words(text: &str) -> Vec<String> {
    text.split_whitespace().map(String::from).collect()
}

/// Expand `$(...)` and `${...}`: recursive variable references and the
/// functions XNU's Makefiles use on export lists. Anything else is refused
/// with the Makefile and the text, so a layout is never guessed.
fn expand(vars: &BTreeMap<String, String>, text: &str, makefile: &Path) -> Result<String, String> {
    let mut out = String::new();
    let mut rest = text;
    while let Some(start) = rest.find('$') {
        out.push_str(&rest[..start]);
        let after = &rest[start + 1..];
        let close = match after.chars().next() {
            Some('(') => ')',
            Some('{') => '}',
            Some('$') => {
                out.push('$');
                rest = &after[1..];
                continue;
            }
            _ => return Err(refuse(makefile, &rest[start..])),
        };
        let inner = &after[1..];
        let mut level = 1usize;
        let mut end = None;
        for (i, c) in inner.char_indices() {
            if c == '(' || c == '{' {
                level += 1;
            } else if c == ')' || c == '}' {
                level -= 1;
                if level == 0 {
                    if c != close {
                        return Err(refuse(makefile, &rest[start..]));
                    }
                    end = Some(i);
                    break;
                }
            }
        }
        let Some(end) = end else {
            return Err(refuse(makefile, &rest[start..]));
        };
        let body = &inner[..end];
        let name = body.trim();
        let value = match name.split_once(char::is_whitespace) {
            None => match vars.get(name) {
                Some(raw) => expand(vars, raw, makefile)?,
                None => String::new(),
            },
            Some((function, arguments)) => match function {
                "sort" => {
                    let mut all = words(&expand(vars, arguments, makefile)?);
                    all.sort();
                    all.dedup();
                    all.join(" ")
                }
                "strip" => words(&expand(vars, arguments, makefile)?).join(" "),
                "filter" | "filter-out" => {
                    let expanded = expand(vars, arguments, makefile)?;
                    let (patterns, list) =
                        split_top_level(&expanded, ',').ok_or_else(|| refuse(makefile, body))?;
                    let patterns = words(patterns);
                    let keep = |word: &String| {
                        patterns.iter().any(|p| matches(p, word)) != (function == "filter-out")
                    };
                    words(list)
                        .iter()
                        .filter(|w| keep(w))
                        .cloned()
                        .collect::<Vec<_>>()
                        .join(" ")
                }
                "patsubst" => {
                    let expanded = expand(vars, arguments, makefile)?;
                    let (pattern, rest) =
                        split_top_level(&expanded, ',').ok_or_else(|| refuse(makefile, body))?;
                    let (replacement, list) =
                        split_top_level(rest, ',').ok_or_else(|| refuse(makefile, body))?;
                    words(list)
                        .iter()
                        .map(|word| substitute(pattern.trim(), replacement.trim(), word))
                        .collect::<Vec<_>>()
                        .join(" ")
                }
                "empty" => {
                    let value = expand(vars, arguments, makefile)?;
                    if words(&value).is_empty() {
                        String::from("1")
                    } else {
                        String::new()
                    }
                }
                "wildcard" => {
                    let mut all = Vec::new();
                    for pattern in words(&expand(vars, arguments, makefile)?) {
                        let dir = makefile.parent().unwrap_or_else(|| Path::new("."));
                        let (glob_dir, file) = match pattern.rsplit_once('/') {
                            Some((glob_dir, file)) => (dir.join(glob_dir), file.to_string()),
                            None => (dir.to_path_buf(), pattern.clone()),
                        };
                        let entries = std::fs::read_dir(&glob_dir).map_err(|e| {
                            format!(
                                "E-HOOK-EXPORT: {}: cannot read {}: {e}",
                                makefile.display(),
                                glob_dir.display()
                            )
                        })?;
                        for entry in entries.flatten() {
                            let name = entry.file_name().to_string_lossy().to_string();
                            if matches(&file, &name) {
                                all.push(match pattern.rsplit_once('/') {
                                    Some((glob_dir, _)) => format!("{glob_dir}/{name}"),
                                    None => name,
                                });
                            }
                        }
                    }
                    all.join(" ")
                }
                _ => return Err(refuse(makefile, body)),
            },
        };
        out.push_str(&value);
        rest = &inner[end + 1..];
    }
    out.push_str(rest);
    Ok(collapse(&out))
}

/// make's `patsubst`: a word matching `pattern`'s single `%` becomes
/// `replacement` with that same `%` replaced by the stem; every other word is
/// kept unchanged.
fn substitute(pattern: &str, replacement: &str, word: &str) -> String {
    let Some((head, tail)) = pattern.split_once('%') else {
        return match pattern == word {
            true => replacement.to_string(),
            false => word.to_string(),
        };
    };
    if word.len() < head.len() + tail.len() || !word.starts_with(head) || !word.ends_with(tail) {
        return word.to_string();
    }
    let stem = &word[head.len()..word.len() - tail.len()];
    match replacement.split_once('%') {
        Some((head, tail)) => format!("{head}{stem}{tail}"),
        None => replacement.to_string(),
    }
}

/// make's `%` pattern, as `filter` uses it.
fn matches(pattern: &str, word: &str) -> bool {
    match pattern.split_once('%') {
        Some((head, tail)) => {
            word.len() >= head.len() + tail.len() && word.starts_with(head) && word.ends_with(tail)
        }
        None => pattern == word,
    }
}

/// A make rule's target line: `$(OBJROOT)/cscope.genhdrs:`, `syscall.h:
/// $(TARGET)/bsd.syscalls.master`. Anything with an assignment operator
/// before its first colon is an assignment, not this.
fn is_rule(line: &str) -> bool {
    match line.find(':') {
        Some(colon) => !line[..colon].contains('='),
        None => false,
    }
}

fn refuse(makefile: &Path, text: &str) -> String {
    format!(
        "E-HOOK-EXPORT: {}: the evaluator does not model {:?}; extend exporthdrs.rs before planning this directory",
        makefile.display(),
        text.trim()
    )
}

/// make collapses each whitespace run in an expanded value to one space.
fn collapse(text: &str) -> String {
    words(text).join(" ")
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use std::path::PathBuf;

    fn argv(edge: &Generate) -> Vec<&str> {
        edge.argv.iter().map(String::as_str).collect()
    }

    /// A tree holding `osfmk/libsa/Makefile` and the files it lists, plus the
    /// `stdlib.h` `EXTRA_MI` lays out, under a directory of its own for each
    /// test and test run. `bsd/sys` and `security` are present with a Makefile
    /// that exports nothing: the real tree has them, and a directory `DIRS`
    /// names without a Makefile is not a tree the hook accepts.
    fn tree(test: &str, makefile_text: &str, files: &[&str]) -> PathBuf {
        let root = crate::test_dir(test);
        let dir = root.join("osfmk/libsa");
        fs::create_dir_all(&dir).unwrap();
        fs::write(dir.join("Makefile"), makefile_text).unwrap();
        for file in files {
            fs::write(dir.join(file), "/* exported */\n").unwrap();
        }
        fs::write(dir.join("stdlib.h"), "/* exported */\n").unwrap();
        for exported in DIRS.iter().filter(|dir| **dir != "osfmk/libsa") {
            let at = root.join(exported);
            fs::create_dir_all(&at).unwrap();
            fs::write(at.join("Makefile"), "# no exports\n").unwrap();
        }
        root
    }

    /// `<string.h>` is `osfmk/libsa/string.h`: the real Makefile lists it as
    /// its only machine independent export, and its export directory is the
    /// component's own. `<stdlib.h>` is the `EXTRA_MI` header beside it, there
    /// for byacc's skeleton. `bsd/sys` is laid out in the same plan, which is
    /// what `<sys/cdefs.h>` in `osfmk/libsa/string.h` needs.
    #[test]
    fn the_real_libsa_makefile_exports_its_string_header() {
        let src = Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .and_then(Path::parent)
            .unwrap()
            .join("Kernel/xnu");
        let out = crate::test_dir("export-real");
        let edges = plan(&src, &out, Path::new("/h"), "arm64-ravynos").unwrap();
        let libsa: Vec<&Generate> = edges
            .iter()
            .filter(|e| e.outputs[0].parent() == Some(&*out.join("EXPORT_HDRS/osfmk")))
            .collect();
        assert_eq!(libsa.len(), 2, "{libsa:?}");
        let edge = libsa[1];
        assert_eq!(edge.outputs, vec![out.join("EXPORT_HDRS/osfmk/string.h")]);
        assert_eq!(edge.inputs[0], src.join("osfmk/libsa/string.h"));
        assert_eq!(edge.inputs[1], src.join("osfmk/libsa/Makefile"));
        assert_eq!(
            argv(edge),
            vec![
                "/h",
                "--export",
                edge.inputs[0].to_str().unwrap(),
                edge.outputs[0].to_str().unwrap(),
            ]
        );
        let extra = libsa[0];
        assert_eq!(extra.outputs, vec![out.join("EXPORT_HDRS/osfmk/stdlib.h")]);
        assert_eq!(extra.inputs, vec![src.join("osfmk/libsa/stdlib.h")]);

        let sys: Vec<&Generate> = edges
            .iter()
            .filter(|e| e.outputs[0].starts_with(out.join("EXPORT_HDRS/bsd/sys")))
            .collect();
        for name in ["cdefs.h", "types.h", "_types.h"] {
            let to = out.join("EXPORT_HDRS/bsd/sys").join(name);
            assert!(
                sys.iter().any(|e| e.outputs == [to.clone()]),
                "no edge for {name}"
            );
        }
        for edge in &sys {
            assert!(edge.inputs[0].is_file(), "{:?}", edge.inputs[0]);
        }
        assert!(
            !edges.iter().any(|e| {
                let out = e.outputs[0].to_string_lossy();
                out.ends_with("syscall.h") || out.ends_with("sysproto.h")
            }),
            "a generated header was planned as a copy"
        );
    }

    /// The assignment forms, continuations and references XNU's export
    /// lists are written with, and a directory below the component's own.
    #[test]
    fn variables_continuations_and_sort_are_evaluated() {
        let root = tree(
            "export-eval",
            "DATAFILES = \\\n\tb.h a.h\n\ntargets = \\\n\tc.h\n\nEXPORT_MI_LIST = $(sort ${DATAFILES})\nEXPORT_MI_LIST += ${targets}\nEXPORT_MI_DIR = mach\n",
            &["a.h", "b.h", "c.h"],
        );
        let out = crate::test_dir("export-eval-out");
        let edges = plan(&root, &out, Path::new("/h"), "x86_64-ravynos").unwrap();
        let names: Vec<String> = edges
            .iter()
            .map(|e| {
                e.outputs[0]
                    .strip_prefix(&out)
                    .unwrap()
                    .display()
                    .to_string()
            })
            .collect();
        assert_eq!(
            names,
            vec![
                "EXPORT_HDRS/osfmk/mach/a.h",
                "EXPORT_HDRS/osfmk/mach/b.h",
                "EXPORT_HDRS/osfmk/mach/c.h",
                "EXPORT_HDRS/osfmk/stdlib.h",
            ]
        );
    }

    /// A header the Makefile lists but the directory does not hold is an
    /// error: the plan would carry an edge that cannot run.
    #[test]
    fn a_listed_header_that_is_missing_is_refused() {
        let root = tree("export-missing", "EXPORT_MI_LIST = gone.h\n", &[]);
        let out = crate::test_dir("export-missing-out");
        let err = plan(&root, &out, Path::new("/h"), "arm64-ravynos").unwrap_err();
        assert!(err.starts_with("E-HOOK-EXPORT"), "{err}");
        assert!(err.contains("gone.h"), "{err}");
    }

    /// A generated header is kept out of the copy edges and named by
    /// `generated_exports` instead: the tree does not hold it, and the step
    /// that writes it (mig, or the system-call generators) owns it.
    #[test]
    fn a_generated_export_list_is_kept_apart() {
        let root = tree(
            "export-generated",
            "EXPORT_MI_LIST = a.h gen.h\nEXPORT_MI_GEN_LIST = gen.h\nEXPORT_MI_DIR = mach\n",
            &["a.h"],
        );
        let out = crate::test_dir("export-generated-out");
        let edges = plan(&root, &out, Path::new("/h"), "arm64-ravynos").unwrap();
        let mach: Vec<&Generate> = edges
            .iter()
            .filter(|e| e.outputs[0].starts_with(out.join("EXPORT_HDRS/osfmk/mach")))
            .collect();
        assert_eq!(mach.len(), 1, "{mach:?}");
        assert_eq!(
            mach[0].outputs,
            vec![out.join("EXPORT_HDRS/osfmk/mach/a.h")]
        );
        let generated = generated_exports(&root, "arm64-ravynos").unwrap();
        assert_eq!(generated, vec![String::from("osfmk/mach/gen.h")]);
    }

    /// The evaluator plans only what it models: a function it does not know
    /// is refused, naming it, rather than expanded to nothing.
    #[test]
    fn an_unmodelled_construct_is_refused() {
        let root = tree(
            "export-unmodelled",
            "EXPORT_MI_LIST = $(shell ls)\n",
            &["a.h"],
        );
        let out = crate::test_dir("export-unmodelled-out");
        let err = plan(&root, &out, Path::new("/h"), "arm64-ravynos").unwrap_err();
        assert!(err.starts_with("E-HOOK-EXPORT"), "{err}");
        assert!(err.contains("shell ls"), "{err}");
    }

    /// `patsubst` rewrites the words that match its `%` pattern and keeps the
    /// rest as they are, which is how `osfmk/kern/Makefile` words its
    /// tightbeam exports.
    #[test]
    fn patsubst_rewrites_the_matching_words_only() {
        let root = tree(
            "export-patsubst",
            "MODULES = a b\nEXPORT_MI_LIST = $(patsubst %,tb_%.h,$(MODULES)) plain.h other.c\n",
            &["tb_a.h", "tb_b.h", "plain.h", "other.c"],
        );
        let out = crate::test_dir("export-patsubst-out");
        let edges = plan(&root, &out, Path::new("/h"), "arm64-ravynos").unwrap();
        let mut names: Vec<String> = edges
            .iter()
            .map(|e| {
                e.outputs[0]
                    .strip_prefix(&out)
                    .unwrap()
                    .display()
                    .to_string()
            })
            .collect();
        names.sort();
        assert_eq!(
            names,
            vec![
                "EXPORT_HDRS/osfmk/other.c",
                "EXPORT_HDRS/osfmk/plain.h",
                "EXPORT_HDRS/osfmk/stdlib.h",
                "EXPORT_HDRS/osfmk/tb_a.h",
                "EXPORT_HDRS/osfmk/tb_b.h",
            ]
        );
    }

    /// `osfmk/kern/Makefile` derives its export list with `patsubst` over
    /// `$(TIGHTBEAM_MODULES)`, which the kernel's context leaves empty; the
    /// list is then its own, and `<kern/priority_queue.h>` — what libkern's
    /// lock helpers include — is planned.
    #[test]
    fn the_real_kern_makefile_plans_priority_queue_h() {
        let src = Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .and_then(Path::parent)
            .unwrap()
            .join("Kernel/xnu");
        let out = crate::test_dir("export-real-kern");
        let edges = plan(&src, &out, Path::new("/h"), "arm64-ravynos").unwrap();
        let kern: Vec<&Generate> = edges
            .iter()
            .filter(|e| e.outputs[0].starts_with(out.join("EXPORT_HDRS/osfmk/kern")))
            .collect();
        assert!(
            kern.iter()
                .any(|e| e.outputs[0].ends_with("priority_queue.h")),
            "no edge for kern/priority_queue.h in {} edges",
            kern.len()
        );
        for edge in &kern {
            assert!(edge.inputs[0].is_file(), "{:?}", edge.inputs[0]);
        }
    }

    /// `ifeq` and `filter` pick the branch a macOS-family build takes, the
    /// same test the embedded-platform guard in XNU's Makefiles makes.
    #[test]
    fn a_conditional_takes_the_platform_branch() {
        let root = tree(
            "export-if",
            "ifeq ($(filter $(SUPPORTED_EMBEDDED_PLATFORMS),$(PLATFORM)),)\nEXPORT_MI_LIST = mac.h\nelse\nEXPORT_MI_LIST = embedded.h\nendif\n",
            &["mac.h", "embedded.h"],
        );
        let out = crate::test_dir("export-if-out");
        let edges = plan(&root, &out, Path::new("/h"), "arm64-ravynos").unwrap();
        assert_eq!(edges.len(), 2, "{edges:?}");
        assert!(edges[0].outputs[0].ends_with("EXPORT_HDRS/osfmk/mac.h"));
        assert!(edges[1].outputs[0].ends_with("EXPORT_HDRS/osfmk/stdlib.h"));
    }
}
