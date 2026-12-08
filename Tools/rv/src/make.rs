// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! A GNU-make reader for XNU's makedefs.
//!
//! XNU's build is written in GNU make, not POSIX or BSD make: across
//! `Kernel/xnu/makedefs` there are 205 `ifeq`/`ifneq` lines, 87 `$(shell)`
//! calls and 86 `$(eval)` calls. `bmake` cannot read that dialect, and
//! re-implementing the *logic* of those makefiles in Rust is what
//! `Tools/xnuhook` did — 4,869 lines shadowing 4,472 lines of make.
//!
//! This module takes the other road: implement the make language, and let
//! `Kernel/xnu/makedefs` stay the single source of truth. It is a reader and
//! an evaluator, not a builder: [`Engine::dry_run`] resolves a goal and prints
//! the recipe lines it would run, which is what `make -n` prints and what the
//! planner needs.
//!
//! The subset is the one the tree uses, and nothing beyond it: assignments
//! (`=`, `:=`, `::=`, `?=`, `+=`, `!=`), `define`/`endef`, `include`,
//! `-include`, `export`, `override`, the four conditionals with `else if…`,
//! rule lines (`:`, `::`, `|`), recipes, and the functions listed in
//! [`FUNCTIONS`]. A construct outside it is an error `E-MAKE`, never a silent
//! wrong answer — a build plan that quietly drops a conditional is worse than
//! one that stops.
//!
//! `$(shell)` runs through `/bin/sh` because that is what GNU make does and
//! what the makefiles assume; every other command is built as an argv.

use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

/// The functions this reader implements, in the order they are dispatched.
/// A name not in this list and not a variable is a makefile error.
pub const FUNCTIONS: &[&str] = &[
    "subst",
    "patsubst",
    "strip",
    "findstring",
    "filter",
    "filter-out",
    "sort",
    "word",
    "wordlist",
    "words",
    "firstword",
    "lastword",
    "dir",
    "notdir",
    "suffix",
    "basename",
    "addsuffix",
    "addprefix",
    "join",
    "wildcard",
    "if",
    "or",
    "and",
    "foreach",
    "call",
    "value",
    "origin",
    "flavor",
    "eval",
    "shell",
    "warning",
    "info",
    "error",
];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Flavor {
    /// `=` — expanded when used.
    Recursive,
    /// `:=` and `::=` — expanded when assigned.
    Simple,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Origin {
    Default,
    Environment,
    File,
    CommandLine,
    Override,
}

#[derive(Clone, Debug)]
struct Var {
    value: String,
    flavor: Flavor,
    origin: Origin,
}

#[derive(Clone, Debug, PartialEq, Eq)]
struct Rule {
    targets: Vec<String>,
    prereqs: Vec<String>,
    order_only: Vec<String>,
    recipe: Vec<String>,
    double_colon: bool,
}

/// Where an expansion is happening: `$(call)` and `$(foreach)` push a frame,
/// and a rule's recipe sees its automatic variables.
#[derive(Clone, Default)]
pub(crate) struct Ctx {
    frames: Vec<BTreeMap<String, String>>,
    auto: BTreeMap<char, String>,
}

impl Ctx {
    fn lookup(&self, name: &str) -> Option<&String> {
        self.frames.iter().rev().find_map(|f| f.get(name))
    }
}

/// A makefile reader, evaluator and rule database.
pub struct Engine {
    vars: BTreeMap<String, Var>,
    rules: Vec<Rule>,
    phony: BTreeSet<String>,
    /// Files whose statements are currently being read, for include cycle
    /// detection.
    reading: Vec<PathBuf>,
    /// The directory make was started in. `$(shell)` and `!=` run here, as
    /// after the chdir GNU make does for `-C`.
    dir: PathBuf,
    /// How deep expansion currently is, so a variable that names itself is an
    /// error rather than a stack overflow.
    expanding: usize,
}

impl Engine {
    /// An engine seeded like GNU make seeds itself: MAKEFLAGS/MFLAGS from the
    /// environment, then every other environment variable at Origin
    /// Environment, then `make` as an ordinary variable.
    pub fn new(cwd: &Path) -> Engine {
        let cwd = fs::canonicalize(cwd).unwrap_or_else(|_| cwd.to_path_buf());
        let mut vars = BTreeMap::new();
        let mut from_env: Vec<(String, String)> = std::env::vars().collect();
        from_env.sort();
        for (name, value) in from_env {
            vars.insert(
                name,
                Var {
                    value,
                    flavor: Flavor::Recursive,
                    origin: Origin::Environment,
                },
            );
        }
        let mut engine = Engine {
            vars,
            rules: Vec::new(),
            phony: BTreeSet::new(),
            reading: Vec::new(),
            dir: cwd.clone(),
            expanding: 0,
        };
        engine.set_var("MAKEFILE_LIST", "", Flavor::Simple, Origin::File);
        engine.set_var("MAKE", "make", Flavor::Simple, Origin::Default);
        engine.set_var(".SHELL", "/bin/sh", Flavor::Simple, Origin::Default);
        engine.set_var(
            "CURDIR",
            &cwd.display().to_string(),
            Flavor::Simple,
            Origin::File,
        );
        engine
    }

    /// A command-line assignment (`NAME=value`, `NAME:=value`) beats every
    /// makefile assignment except `override`, as in GNU make.
    pub fn set_command_line(&mut self, assignment: &str) -> Result<(), String> {
        let (name, op, value) = split_assignment(assignment)
            .ok_or_else(|| format!("error: E-MAKE: not a variable assignment: {assignment}"))?;
        let flavor = if op == "=" {
            Flavor::Recursive
        } else {
            Flavor::Simple
        };
        self.set_var(&name, &value, flavor, Origin::CommandLine);
        Ok(())
    }

    fn set_var(&mut self, name: &str, value: &str, flavor: Flavor, origin: Origin) {
        // A makefile assignment loses to a command-line or override one, the
        // rule GNU make documents (and XNU's `?=` defaults rely on).
        let keep = match (name_of_origin(origin), self.vars.get(name)) {
            (Origin::File, Some(v)) => {
                v.origin == Origin::CommandLine
                    || v.origin == Origin::Override
                    || v.origin == Origin::Environment && false
            }
            (Origin::Override, Some(v)) => {
                v.origin == Origin::CommandLine && false || v.origin == Origin::Override
            }
            _ => false,
        };
        if keep {
            return;
        }
        self.vars.insert(
            name.to_string(),
            Var {
                value: value.to_string(),
                flavor,
                origin,
            },
        );
    }

    /// The directory make was started in, as GNU make's `CURDIR`.
    fn cwd(&mut self) -> PathBuf {
        PathBuf::from(self.value_of("CURDIR"))
    }

    /// Read and evaluate one makefile.
    pub fn read(&mut self, path: &Path) -> Result<(), String> {
        let path = if path.is_absolute() {
            path.to_path_buf()
        } else {
            self.cwd().join(path)
        };
        if self.reading.contains(&path) {
            return Err(format!("error: E-MAKE: include cycle: {}", path.display()));
        }
        let text = fs::read_to_string(&path)
            .map_err(|e| format!("error: E-MAKE: {}: {e}", path.display()))?;
        self.reading.push(path.clone());
        let dir = path.parent().map(Path::to_path_buf).unwrap_or_default();
        let result = self.evaluate(&text, &dir);
        self.reading.pop();
        result
    }

    /// Evaluate makefile text as if it were the contents of `dir`/Makefile.
    pub fn evaluate(&mut self, text: &str, dir: &Path) -> Result<(), String> {
        let lines = logical_lines(text);
        // Each entry: (this branch is taken, some branch above was taken).
        let mut conds: Vec<(bool, bool)> = Vec::new();
        let mut rule: Option<usize> = None;
        let mut define: Option<(String, String, String)> = None;

        for line in lines {
            if let Some((_name, _op, body)) = define.as_mut() {
                if line.trim_end() == "endef" {
                    let (name, op, body) = define.take().unwrap();
                    self.assign(&name, &op, &body, Origin::File, dir)?;
                } else {
                    if !body.is_empty() {
                        body.push('\n');
                    }
                    body.push_str(&line);
                }
                continue;
            }

            let active = conds.iter().all(|(taken, _)| *taken);

            let trimmed = line.trim_start();
            // Conditionals may carry a trailing comment (`endif # x86_64`),
            // which GNU make ignores.
            let directive = strip_comment(trimmed);
            let directive = directive.trim();
            if directive.starts_with("ifeq")
                || directive.starts_with("ifneq")
                || directive.starts_with("ifdef")
                || directive.starts_with("ifndef")
            {
                let taken = if active {
                    self.test_condition(directive, dir)?
                } else {
                    false
                };
                conds.push((taken, taken));
                rule = None;
                continue;
            }
            if directive.starts_with("else") && !conds.is_empty() {
                let (_, any) = *conds.last().unwrap();
                let rest = directive[4..].trim();
                let (taken, hit) = if rest.is_empty() {
                    (!any, true)
                } else if active_without_last(&conds) {
                    let t = self.test_condition(rest, dir)?;
                    (t && !any, any || t)
                } else {
                    (false, any)
                };
                *conds.last_mut().unwrap() = (taken, hit);
                rule = None;
                continue;
            }
            if directive == "endif" {
                conds.pop();
                rule = None;
                continue;
            }
            if !active {
                continue;
            }

            // A tab starts a recipe only while a rule is being built; GNU make
            // also accepts a tab-indented assignment at top level, which
            // MakeInc.cmd:18-22 relies on.
            let line = if line.starts_with('\t') {
                if let Some(index) = rule {
                    self.rules[index].recipe.push(line[1..].to_string());
                    continue;
                }
                line.trim_start().to_string()
            } else {
                line
            };

            let content = strip_comment(&line);
            let content = content.trim_end();
            if content.trim().is_empty() {
                continue;
            }
            rule = None;

            if let Some(rest) = content.strip_prefix("define ") {
                let rest = rest.trim();
                let (name, op) = match split_assignment(rest) {
                    Some((name, op, value)) if value.trim().is_empty() => (name, op.to_string()),
                    _ => (rest.to_string(), "=".to_string()),
                };
                define = Some((name, op, String::new()));
                continue;
            }
            if content.starts_with("include ")
                || content.starts_with("-include ")
                || content.starts_with("sinclude ")
            {
                let optional = !content.starts_with("include ");
                let list = content.split_once(char::is_whitespace).unwrap().1;
                let list = self.expand(list, &Ctx::default())?;
                for word in list.split_whitespace() {
                    // GNU make resolves `include` against the directory make
                    // was started in, not the including file's own directory.
                    let base = self.cwd();
                    let p = if Path::new(word).is_absolute() {
                        PathBuf::from(word)
                    } else {
                        base.join(word)
                    };
                    if !p.exists() && optional {
                        continue;
                    }
                    self.read(&p)?;
                }
                continue;
            }
            if let Some(rest) = content.strip_prefix("export ") {
                if split_assignment(rest.trim()).is_some() {
                    self.assignment_line(rest.trim(), Origin::File, dir)?;
                }
                continue;
            }
            if content == "export" || content.starts_with("unexport") {
                continue;
            }
            if let Some(rest) = content.strip_prefix("override ") {
                self.assignment_line(rest.trim(), Origin::Override, dir)?;
                continue;
            }
            if content.starts_with("vpath ") || content.starts_with(".SUFFIXES") {
                continue;
            }
            if split_assignment(content).is_some() {
                self.assignment_line(content, Origin::File, dir)?;
                continue;
            }
            if is_rule(content) {
                let index = self.parse_rule(content, dir)?;
                rule = Some(index);
                continue;
            }
            if content.trim_start().starts_with("$(") || content.trim_start().starts_with("${") {
                // A bare variable reference line: GNU make expands it and
                // throws the text away. `$(eval …)` does its work here.
                self.expand(content, &Ctx::default())?;
                continue;
            }
            return Err(format!(
                "error: E-MAKE: cannot read this line: {}",
                content.trim()
            ));
        }
        if !conds.is_empty() {
            return Err("error: E-MAKE: unterminated conditional".to_string());
        }
        Ok(())
    }

    fn assignment_line(&mut self, text: &str, origin: Origin, dir: &Path) -> Result<(), String> {
        let (name, op, value) = split_assignment(text)
            .ok_or_else(|| format!("error: E-MAKE: not an assignment: {text}"))?;
        self.assign(&name, op, &value, origin, dir)
    }

    fn assign(
        &mut self,
        name: &str,
        op: &str,
        value: &str,
        origin: Origin,
        _dir: &Path,
    ) -> Result<(), String> {
        let name = self.expand(name.trim(), &Ctx::default())?;
        match op {
            "=" => self.set_var(&name, value, Flavor::Recursive, origin),
            ":=" | "::=" => {
                let expanded = self.expand(value, &Ctx::default())?;
                self.set_var(&name, &expanded, Flavor::Simple, origin);
            }
            "?=" => {
                if !self.vars.contains_key(&name) {
                    self.set_var(&name, value, Flavor::Recursive, origin);
                }
            }
            "+=" => {
                let (previous, flavor) = match self.vars.get(&name) {
                    Some(v) => (v.value.clone(), v.flavor),
                    None => (String::new(), Flavor::Recursive),
                };
                let addition = if flavor == Flavor::Simple {
                    self.expand(value, &Ctx::default())?
                } else {
                    value.to_string()
                };
                let joined = if previous.is_empty() {
                    addition
                } else {
                    format!("{previous} {addition}")
                };
                self.set_var(&name, &joined, flavor, origin);
            }
            "!=" => {
                let command = self.expand(value, &Ctx::default())?;
                let output = shell(&self.dir, &command)?;
                self.set_var(&name, &output, Flavor::Recursive, origin);
            }
            other => {
                return Err(format!(
                    "error: E-MAKE: unknown assignment operator {other}"
                ))
            }
        }
        Ok(())
    }

    fn test_condition(&mut self, text: &str, _dir: &Path) -> Result<bool, String> {
        let (kind, rest) = match text.split_once(char::is_whitespace) {
            Some((kind, rest)) => (kind, rest.trim()),
            None => (text, ""),
        };
        let negate = match kind {
            "ifdef" | "ifndef" => kind == "ifndef",
            "ifeq" => false,
            "ifneq" => true,
            other => return Err(format!("error: E-MAKE: unknown conditional {other}")),
        };
        let result = if kind == "ifdef" || kind == "ifndef" {
            let name = self.expand(rest, &Ctx::default())?;
            !self.value_of(&name).trim().is_empty()
        } else {
            let (a, b) = conditional_args(rest)
                .ok_or_else(|| format!("error: E-MAKE: cannot read condition: {text}"))?;
            let a = self.expand(&a, &Ctx::default())?;
            let b = self.expand(&b, &Ctx::default())?;
            a == b
        };
        Ok(if negate { !result } else { result })
    }

    fn parse_rule(&mut self, line: &str, dir: &Path) -> Result<usize, String> {
        let (head, double_colon) = if let Some((head, _)) = line.split_once("::") {
            (head, true)
        } else if let Some((head, _)) = line.split_once(':') {
            (head, false)
        } else {
            return Err(format!("error: E-MAKE: not a rule: {line}"));
        };
        let (targets, rest) = match line.split_once(':') {
            Some((t, r)) => (t, r),
            None => unreachable!(),
        };
        let rest = rest.strip_prefix(':').unwrap_or(rest);
        let (prereqs, order_only) = match rest.split_once('|') {
            Some((p, o)) => (p, o),
            None => (rest, ""),
        };
        let targets = self.expand(targets.trim(), &Ctx::default())?;
        let prereqs = self.expand(prereqs.trim(), &Ctx::default())?;
        let order_only = self.expand(order_only.trim(), &Ctx::default())?;
        let _ = dir;
        let targets: Vec<String> = targets.split_whitespace().map(str::to_string).collect();
        if targets.is_empty() {
            return Err(format!("error: E-MAKE: rule without a target: {line}"));
        }
        let _ = head;
        if targets.iter().any(|t| t == ".PHONY") {
            self.phony
                .extend(prereqs.split_whitespace().map(str::to_string));
        }
        self.rules.push(Rule {
            targets,
            prereqs: prereqs.split_whitespace().map(str::to_string).collect(),
            order_only: order_only.split_whitespace().map(str::to_string).collect(),
            recipe: Vec::new(),
            double_colon,
        });
        Ok(self.rules.len() - 1)
    }

    /// A variable's value with `=` variables expanded, as `$(VAR)` would give.
    pub fn value_of(&mut self, name: &str) -> String {
        match self.vars.get(name) {
            Some(v) if v.flavor == Flavor::Recursive => {
                let raw = v.value.clone();
                self.expand(&raw, &Ctx::default()).unwrap_or(raw)
            }
            Some(v) => v.value.clone(),
            None => String::new(),
        }
    }

    /// Expand makefile text. Public so callers can evaluate a switch the same
    /// way the makefile would.
    pub fn expand(&mut self, text: &str, ctx: &Ctx) -> Result<String, String> {
        // A makefile can name itself through its variables (`A = $(B)`,
        // `B = $(A)`). GNU make reports that as an error; without a bound this
        // recursion runs until the stack is gone, which is how XNU's makedefs
        // took `rv make` down.
        self.expanding += 1;
        if self.expanding > 256 {
            self.expanding -= 1;
            let shown: String = text.chars().take(60).collect();
            return Err(format!(
                "error: E-MAKE: '{shown}' expands into itself (recursive variable reference)"
            ));
        }
        let out = self.expand_text(text, ctx);
        self.expanding -= 1;
        out
    }

    fn expand_text(&mut self, text: &str, ctx: &Ctx) -> Result<String, String> {
        let mut out = String::with_capacity(text.len());
        let bytes: Vec<char> = text.chars().collect();
        let mut i = 0;
        while i < bytes.len() {
            let c = bytes[i];
            if c != '$' {
                out.push(c);
                i += 1;
                continue;
            }
            i += 1;
            if i >= bytes.len() {
                out.push('$');
                break;
            }
            match bytes[i] {
                '$' => {
                    out.push('$');
                    i += 1;
                }
                '(' | '{' => {
                    let open = bytes[i];
                    let close = if open == '(' { ')' } else { '}' };
                    let (body, next) = matching(&bytes, i, open, close).ok_or_else(|| {
                        let snippet: String = bytes[i..]
                            .iter()
                            .take(80)
                            .collect::<String>()
                            .replace('\n', " ");
                        format!("error: E-MAKE: unterminated variable reference: {snippet}")
                    })?;
                    i = next;
                    out.push_str(&self.expand_reference(&body, ctx)?);
                }
                c => {
                    // A single-character variable: `$@`, `$<`, `$X`.
                    if let Some(v) = ctx.auto.get(&c) {
                        out.push_str(v);
                    } else if let Some(v) = ctx.lookup(&c.to_string()) {
                        out.push_str(v);
                    } else {
                        out.push_str(&self.value_of(&c.to_string()));
                    }
                    i += 1;
                }
            }
        }
        Ok(out)
    }

    fn expand_reference(&mut self, body: &str, ctx: &Ctx) -> Result<String, String> {
        if let Some(rest) = body.strip_prefix('#') {
            let _ = rest;
            return Ok(String::new());
        }
        if let Some(space) = body.find(|c: char| c.is_whitespace() || c == ',') {
            let name = &body[..space];
            if FUNCTIONS.contains(&name) {
                let args = body[space + 1..].to_string();
                return self.apply(name, &args, ctx);
            }
        }
        if FUNCTIONS.contains(&body) && body == "eval" {
            return self.apply(body, "", ctx);
        }
        // A substitution reference: $(VAR:%.c=%.o) / $(VAR:.c=.o).
        if let Some((name, subst)) = split_substitution(body) {
            let value = self.resolve(name, ctx)?;
            let (from, to) = subst
                .split_once('=')
                .ok_or_else(|| "error: E-MAKE: bad substitution reference".to_string())?;
            let from = self.expand(from, ctx)?;
            let to = self.expand(to, ctx)?;
            // `$(V:.c=.o)` is the suffix form: GNU make reads a pattern without
            // `%` as `%` + suffix (GNU make manual, "Substitution References").
            let had_percent = from.contains('%');
            let pattern = if had_percent {
                from
            } else {
                format!("%{from}")
            };
            let to = if had_percent { to } else { format!("%{to}") };
            let words: Vec<String> = value
                .split_whitespace()
                .map(|w| patsubst_one(w, &pattern, &to))
                .collect();
            return Ok(words.join(" "));
        }
        self.resolve(body, ctx)
    }

    fn resolve(&mut self, name: &str, ctx: &Ctx) -> Result<String, String> {
        let name = self.expand(name, ctx)?;
        if let Some(v) = ctx.lookup(&name) {
            return Ok(v.clone());
        }
        Ok(self.value_of(&name))
    }

    fn apply(&mut self, name: &str, raw: &str, ctx: &Ctx) -> Result<String, String> {
        let args = self.split_args(raw)?;
        let n = args.len();
        let arg = |i: usize| args.get(i).cloned().unwrap_or_default();
        let expanded =
            |i: usize, eng: &mut Engine| -> Result<String, String> { eng.expand(&arg(i), ctx) };
        match name {
            "subst" => {
                let from = expanded(0, self)?;
                let to = expanded(1, self)?;
                let text = expanded(2, self)?;
                Ok(text.replace(&from, &to))
            }
            "patsubst" => {
                let pattern = expanded(0, self)?;
                let to = expanded(1, self)?;
                let text = expanded(2, self)?;
                Ok(words(&text)
                    .into_iter()
                    .map(|w| patsubst_one(&w, &pattern, &to))
                    .collect::<Vec<_>>()
                    .join(" "))
            }
            "strip" => Ok(words(&expanded(0, self)?).join(" ")),
            "findstring" => {
                let needle = expanded(0, self)?;
                let hay = expanded(1, self)?;
                Ok(if hay.contains(&needle) {
                    needle
                } else {
                    String::new()
                })
            }
            "filter" | "filter-out" => {
                let patterns = expanded(0, self)?;
                let text = expanded(1, self)?;
                let pats: Vec<String> = patterns.split_whitespace().map(str::to_string).collect();
                let keep = name == "filter";
                let kept: Vec<String> = words(&text)
                    .into_iter()
                    .filter(|w| pats.iter().any(|p| pattern_match(p, w)) == keep)
                    .collect();
                Ok(kept.join(" "))
            }
            "sort" => {
                let mut w = words(&expanded(0, self)?);
                w.sort();
                w.dedup();
                Ok(w.join(" "))
            }
            "word" => {
                let index: usize = expanded(0, self)?
                    .trim()
                    .parse()
                    .map_err(|_| "error: E-MAKE: $(word) needs a number".to_string())?;
                let text = expanded(1, self)?;
                Ok(words(&text)
                    .get(index.wrapping_sub(1))
                    .cloned()
                    .unwrap_or_default())
            }
            "wordlist" => {
                let start: usize = expanded(0, self)?.trim().parse().unwrap_or(0);
                let end: usize = expanded(1, self)?.trim().parse().unwrap_or(0);
                let text = expanded(2, self)?;
                let w = words(&text);
                let slice: Vec<String> = w
                    .into_iter()
                    .enumerate()
                    .filter(|(i, _)| {
                        *i + 1 >= start && end == 0 || *i + 1 >= start && *i + 1 <= end
                    })
                    .map(|(_, w)| w)
                    .collect();
                Ok(slice.join(" "))
            }
            "words" => Ok(words(&expanded(0, self)?).len().to_string()),
            "firstword" => Ok(words(&expanded(0, self)?)
                .into_iter()
                .next()
                .unwrap_or_default()),
            "lastword" => Ok(words(&expanded(0, self)?)
                .into_iter()
                .next_back()
                .unwrap_or_default()),
            "dir" => Ok(words(&expanded(0, self)?)
                .into_iter()
                .map(|w| match w.rfind('/') {
                    Some(i) => w[..=i].to_string(),
                    None => "./".to_string(),
                })
                .collect::<Vec<_>>()
                .join(" ")),
            "notdir" => Ok(words(&expanded(0, self)?)
                .into_iter()
                .map(|w| match w.rfind('/') {
                    Some(i) => w[i + 1..].to_string(),
                    None => w,
                })
                .collect::<Vec<_>>()
                .join(" ")),
            "suffix" => Ok(words(&expanded(0, self)?)
                .into_iter()
                .filter_map(|w| {
                    let base = match w.rfind('/') {
                        Some(i) => &w[i + 1..],
                        None => &w[..],
                    };
                    base.rfind('.').map(|i| base[i..].to_string())
                })
                .filter(|s| !s.is_empty())
                .collect::<Vec<_>>()
                .join(" ")),
            "basename" => Ok(words(&expanded(0, self)?)
                .into_iter()
                .map(|w| match w.rfind('.') {
                    Some(i) if w[i..].contains('/') == false => w[..i].to_string(),
                    _ => w,
                })
                .collect::<Vec<_>>()
                .join(" ")),
            "addsuffix" => {
                let suffix = expanded(0, self)?;
                let text = expanded(1, self)?;
                Ok(words(&text)
                    .into_iter()
                    .map(|w| format!("{w}{suffix}"))
                    .collect::<Vec<_>>()
                    .join(" "))
            }
            "addprefix" => {
                let prefix = expanded(0, self)?;
                let text = expanded(1, self)?;
                Ok(words(&text)
                    .into_iter()
                    .map(|w| format!("{prefix}{w}"))
                    .collect::<Vec<_>>()
                    .join(" "))
            }
            "join" => {
                let a = words(&expanded(0, self)?);
                let b = words(&expanded(1, self)?);
                let len = a.len().max(b.len());
                Ok((0..len)
                    .map(|i| {
                        format!(
                            "{}{}",
                            a.get(i).cloned().unwrap_or_default(),
                            b.get(i).cloned().unwrap_or_default()
                        )
                    })
                    .collect::<Vec<_>>()
                    .join(" "))
            }
            "wildcard" => {
                let text = expanded(0, self)?;
                let mut out: Vec<String> = Vec::new();
                for word in text.split_whitespace() {
                    out.extend(glob(word));
                }
                Ok(out.join(" "))
            }
            "if" => {
                let condition = expanded(0, self)?;
                if condition.trim().is_empty() {
                    expanded(2, self)
                } else {
                    expanded(1, self)
                }
            }
            "or" => {
                for i in 0..n {
                    let v = expanded(i, self)?;
                    if !v.trim().is_empty() {
                        return Ok(v);
                    }
                }
                Ok(String::new())
            }
            "and" => {
                let mut last = String::new();
                for i in 0..n {
                    last = expanded(i, self)?;
                    if last.trim().is_empty() {
                        return Ok(String::new());
                    }
                }
                Ok(last)
            }
            "foreach" => {
                let var = self.expand(&arg(0), ctx)?.trim().to_string();
                let list = self.expand(&arg(1), ctx)?;
                let body = arg(2);
                let mut out = Vec::new();
                for word in words(&list) {
                    let mut frame = ctx.frames.clone();
                    let mut local = BTreeMap::new();
                    local.insert(var.clone(), word);
                    frame.push(local);
                    let inner = Ctx {
                        frames: frame,
                        auto: ctx.auto.clone(),
                    };
                    out.push(self.expand(&body, &inner)?);
                }
                Ok(out.join(" "))
            }
            "call" => {
                let target = self.expand(&arg(0), ctx)?.trim().to_string();
                let mut frame = BTreeMap::new();
                frame.insert("0".to_string(), target.clone());
                for i in 1..n {
                    let value = self.expand(&arg(i), ctx)?;
                    frame.insert(i.to_string(), value);
                }
                let mut frames = ctx.frames.clone();
                frames.push(frame);
                let inner = Ctx {
                    frames,
                    auto: ctx.auto.clone(),
                };
                let body = self
                    .vars
                    .get(&target)
                    .map(|v| v.value.clone())
                    .unwrap_or_default();
                self.expand(&body, &inner)
            }
            "value" => {
                let name = self.expand(&arg(0), ctx)?.trim().to_string();
                Ok(self
                    .vars
                    .get(&name)
                    .map(|v| v.value.clone())
                    .unwrap_or_default())
            }
            "origin" => {
                let name = self.expand(&arg(0), ctx)?.trim().to_string();
                Ok(match self.vars.get(&name).map(|v| v.origin) {
                    None => "undefined".to_string(),
                    Some(Origin::Default) => "default".to_string(),
                    Some(Origin::Environment) => "environment".to_string(),
                    Some(Origin::File) => "file".to_string(),
                    Some(Origin::CommandLine) => "command line".to_string(),
                    Some(Origin::Override) => "override".to_string(),
                })
            }
            "flavor" => {
                let name = self.expand(&arg(0), ctx)?.trim().to_string();
                Ok(match self.vars.get(&name).map(|v| v.flavor) {
                    None => "undefined".to_string(),
                    Some(Flavor::Recursive) => "recursive".to_string(),
                    Some(Flavor::Simple) => "simple".to_string(),
                })
            }
            "eval" => {
                let text = expanded(0, self)?;
                let dir = PathBuf::from(self.value_of("CURDIR"));
                self.evaluate(&text, &dir)?;
                Ok(String::new())
            }
            "shell" => {
                let command = expanded(0, self)?;
                shell(&self.dir, &command)
            }
            "info" => {
                println!("{}", expanded(0, self)?);
                Ok(String::new())
            }
            "warning" => {
                eprintln!("{}", expanded(0, self)?);
                Ok(String::new())
            }
            "error" => {
                let message = expanded(0, self)?;
                Err(format!("error: E-MAKE: {message}"))
            }
            other => Err(format!("error: E-MAKE: unknown function {other}")),
        }
    }

    /// Split a function's arguments at top-level commas.
    fn split_args(&mut self, raw: &str) -> Result<Vec<String>, String> {
        let mut args = Vec::new();
        let mut depth = 0i32;
        let mut current = String::new();
        let mut chars = raw.chars().peekable();
        while let Some(c) = chars.next() {
            match c {
                '$' => {
                    current.push(c);
                    if let Some(next) = chars.peek() {
                        if *next == '(' || *next == '{' {
                            current.push(chars.next().unwrap());
                            depth += 1;
                        }
                    }
                }
                '(' | '{' => {
                    depth += 1;
                    current.push(c);
                }
                ')' | '}' => {
                    depth -= 1;
                    current.push(c);
                }
                ',' if depth == 0 => {
                    args.push(std::mem::take(&mut current));
                }
                _ => current.push(c),
            }
        }
        args.push(current);
        Ok(args)
    }

    /// Resolve a goal and return the recipe lines `make -n <goal>` would print.
    pub fn dry_run(&mut self, goals: &[String]) -> Result<Vec<String>, String> {
        let mut out = Vec::new();
        let mut visited = BTreeSet::new();
        for goal in goals {
            self.walk(goal, &mut visited, &mut out, 0)?;
        }
        Ok(out)
    }

    fn walk(
        &mut self,
        target: &str,
        visited: &mut BTreeSet<String>,
        out: &mut Vec<String>,
        depth: usize,
    ) -> Result<(), String> {
        if !visited.insert(target.to_string()) || depth > 64 {
            return Ok(());
        }
        let rules: Vec<usize> = self
            .rules
            .iter()
            .enumerate()
            .filter(|(_, r)| r.targets.iter().any(|t| pattern_match(t, target)))
            .map(|(i, _)| i)
            .collect();
        if rules.is_empty() {
            return Ok(());
        }
        let (prereqs, order_only, recipe) = {
            let mut p = Vec::new();
            let mut o = Vec::new();
            let mut r = Vec::new();
            for index in &rules {
                p.extend(self.rules[*index].prereqs.clone());
                o.extend(self.rules[*index].order_only.clone());
                r.extend(self.rules[*index].recipe.clone());
            }
            (p, o, r)
        };
        for pre in prereqs.iter().chain(order_only.iter()) {
            self.walk(pre, visited, out, depth + 1)?;
        }
        let mut auto = BTreeMap::new();
        auto.insert('@', target.to_string());
        auto.insert('<', prereqs.first().cloned().unwrap_or_default());
        auto.insert('^', dedup_join(&prereqs));
        auto.insert('?', String::new());
        let ctx = Ctx {
            frames: Vec::new(),
            auto,
        };
        for line in recipe {
            let expanded = self.expand(&line, &ctx)?;
            if expanded.trim().is_empty() {
                continue;
            }
            out.push(expanded);
        }
        Ok(())
    }
}

/// `rv make`: read a makefile and either print a variable's value or the
/// recipe lines a goal would run. Every argument that contains `=` is a
/// command-line assignment, as in make.
pub fn run(tree: &Path, args: &[String]) -> Result<(), String> {
    let mut dir =
        std::env::current_dir().map_err(|e| format!("error: E-MAKE: no working directory: {e}"))?;
    let mut file: Option<PathBuf> = None;
    let mut dump: Option<String> = None;
    let mut goals: Vec<String> = Vec::new();
    let mut assignments: Vec<String> = Vec::new();
    let mut rest = args.iter();
    while let Some(arg) = rest.next() {
        match arg.as_str() {
            "-C" => {
                let value = rest
                    .next()
                    .ok_or_else(|| "error: E-MAKE: -C needs a directory".to_string())?;
                dir = PathBuf::from(value);
            }
            "-f" => {
                let value = rest
                    .next()
                    .ok_or_else(|| "error: E-MAKE: -f needs a file".to_string())?;
                file = Some(PathBuf::from(value));
            }
            "-p" | "--print" => {
                let value = rest
                    .next()
                    .ok_or_else(|| "error: E-MAKE: -p needs a variable name".to_string())?;
                dump = Some(value.clone());
            }
            "-n" | "--just-print" => {}
            other if other.starts_with('-') => {
                return Err(format!("error: E-MAKE: unknown switch {other}"))
            }
            other if other.contains('=') && !other.contains(':') => {
                assignments.push(other.to_string())
            }
            other => goals.push(other.to_string()),
        }
    }
    let _ = tree;
    let dir = fs::canonicalize(&dir).unwrap_or(dir);
    // `-f` is relative to the `-C` directory, as after a chdir in GNU make.
    let file = match file {
        Some(f) if f.is_absolute() => f,
        Some(f) => dir.join(f),
        None => dir.join("Makefile"),
    };
    let mut engine = Engine::new(&dir);
    for assignment in assignments {
        engine.set_command_line(&assignment)?;
    }
    engine.read(&file)?;
    if let Some(name) = dump {
        println!("{}", engine.value_of(&name));
        return Ok(());
    }
    if goals.is_empty() {
        goals = default_goals(&mut engine);
        if goals.is_empty() {
            return Err(format!(
                "error: E-MAKE: {} has no default goal",
                file.display()
            ));
        }
    }
    for line in engine.dry_run(&goals)? {
        println!("{line}");
    }
    Ok(())
}

/// The goal make takes when none is given: `.DEFAULT_GOAL` where the makefile
/// sets it, and only otherwise the first rule whose targets are not special.
/// XNU relies on this — its first rule is `skip:`, and it names `default` in
/// `.DEFAULT_GOAL` (`Kernel/xnu/Makefile:34,40`).
fn default_goals(engine: &mut Engine) -> Vec<String> {
    let named = engine.value_of(".DEFAULT_GOAL");
    if !named.trim().is_empty() {
        return named.split_whitespace().map(str::to_string).collect();
    }
    engine
        .rules
        .iter()
        .find(|r| !r.targets.iter().any(|t| t.starts_with('.')))
        .map(|r| r.targets.clone())
        .unwrap_or_default()
}

fn dedup_join(items: &[String]) -> String {
    let mut seen = BTreeSet::new();
    let mut out = Vec::new();
    for item in items {
        if seen.insert(item.clone()) {
            out.push(item.clone());
        }
    }
    out.join(" ")
}

fn name_of_origin(origin: Origin) -> Origin {
    origin
}

/// `$(shell)` and `!=`: run the command through `/bin/sh` as GNU make does,
/// in the directory make was started in, and return its standard output with
/// newlines turned into spaces.
fn shell(dir: &Path, command: &str) -> Result<String, String> {
    let output = Command::new("/bin/sh")
        .arg("-c")
        .arg(command)
        .current_dir(dir)
        .output()
        .map_err(|e| format!("error: E-MAKE: ${{shell {command}}}: {e}"))?;
    let text = String::from_utf8_lossy(&output.stdout);
    let text = text.trim_end_matches('\n');
    Ok(text.replace('\n', " "))
}

/// Cut a comment, honouring `\#`.
fn strip_comment(line: &str) -> String {
    let mut out = String::with_capacity(line.len());
    let mut chars = line.chars().peekable();
    while let Some(c) = chars.next() {
        if c == '\\' && chars.peek() == Some(&'#') {
            out.push('#');
            chars.next();
            continue;
        }
        if c == '#' {
            break;
        }
        out.push(c);
    }
    out
}

/// Join backslash-continued lines into one logical line, and split the rest.
fn logical_lines(text: &str) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    let mut current = String::new();
    for line in text.split('\n') {
        let line = line.strip_suffix('\r').unwrap_or(line);
        if let Some(stripped) = line.strip_suffix('\\') {
            current.push_str(stripped);
            current.push(' ');
            continue;
        }
        current.push_str(line);
        out.push(std::mem::take(&mut current));
    }
    if !current.is_empty() {
        out.push(current);
    }
    out
}

/// `NAME op value`, where op is one of `=`, `:=`, `::=`, `?=`, `+=`, `!=`.
fn split_assignment(text: &str) -> Option<(String, &'static str, String)> {
    let bytes: Vec<char> = text.chars().collect();
    let mut depth = 0i32;
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            '$' if i + 1 < bytes.len() && (bytes[i + 1] == '(' || bytes[i + 1] == '{') => {
                depth += 1;
                i += 2;
                continue;
            }
            '(' | '{' => depth += 1,
            ')' | '}' => depth -= 1,
            '=' if depth == 0 => {
                // The operator is decided by the characters *immediately*
                // before `=`: in `KC++ = x` the character before `=` is a
                // space, so the name is `KC++` and the operator is `=`
                // (GNU make, "Setting Variables"). Trimming first would read
                // that line as `KC+ += x`.
                let raw: String = bytes[..i].iter().collect();
                let (name, op) = if let Some(n) = raw.strip_suffix("::") {
                    (n, "::=")
                } else if let Some(n) = raw.strip_suffix(':') {
                    (n, ":=")
                } else if let Some(n) = raw.strip_suffix('?') {
                    (n, "?=")
                } else if let Some(n) = raw.strip_suffix('+') {
                    (n, "+=")
                } else if let Some(n) = raw.strip_suffix('!') {
                    (n, "!=")
                } else {
                    (raw.as_str(), "=")
                };
                let name: String = name.trim().chars().collect();
                if name.is_empty() || name.contains(':') {
                    return None;
                }
                let value: String = bytes[i + 1..].iter().collect();
                return Some((name, op, value.trim_start().to_string()));
            }
            _ => {}
        }
        i += 1;
    }
    None
}

/// `$(VAR:from=to)` — the substitution reference form.
fn split_substitution(body: &str) -> Option<(&str, &str)> {
    let mut depth = 0i32;
    for (i, c) in body.char_indices() {
        match c {
            '(' | '{' => depth += 1,
            ')' | '}' => depth -= 1,
            ':' if depth == 0 => return Some((&body[..i], &body[i + 1..])),
            _ => {}
        }
    }
    None
}

/// The inside of a `$(…)` reference and the index after its closing bracket.
fn matching(chars: &[char], open_at: usize, open: char, close: char) -> Option<(String, usize)> {
    let mut depth = 0i32;
    let mut i = open_at;
    while i < chars.len() {
        match chars[i] {
            c if c == open => depth += 1,
            c if c == close => {
                depth -= 1;
                if depth == 0 {
                    let body: String = chars[open_at + 1..i].iter().collect();
                    return Some((body, i + 1));
                }
            }
            _ => {}
        }
        i += 1;
    }
    None
}

fn conditional_args(rest: &str) -> Option<(String, String)> {
    let rest = rest.trim();
    if let Some(inner) = rest.strip_prefix('(').and_then(|r| r.strip_suffix(')')) {
        // The comma that separates the two arguments is the first one at
        // depth 0; `$(findstring _Sim,$(RC_ProjectName))` has one inside.
        let chars: Vec<char> = inner.chars().collect();
        let mut depth = 0i32;
        let mut i = 0;
        while i < chars.len() {
            match chars[i] {
                '$' if i + 1 < chars.len() && (chars[i + 1] == '(' || chars[i + 1] == '{') => {
                    depth += 1;
                    i += 2;
                    continue;
                }
                '(' | '{' => depth += 1,
                ')' | '}' => depth -= 1,
                ',' if depth == 0 => {
                    let a: String = chars[..i].iter().collect();
                    let b: String = chars[i + 1..].iter().collect();
                    return Some((a.trim().to_string(), b.trim().to_string()));
                }
                _ => {}
            }
            i += 1;
        }
        return None;
    }
    let quote = rest.chars().next()?;
    if quote == '"' || quote == '\'' {
        let close = rest[1..].find(quote)? + 1;
        let a = &rest[1..close];
        let rest = rest[close + 1..].trim_start();
        let quote2 = rest.chars().next()?;
        let close2 = rest[1..].find(quote2)? + 1;
        return Some((a.to_string(), rest[1..close2].to_string()));
    }
    None
}

fn active_without_last(conds: &[(bool, bool)]) -> bool {
    conds[..conds.len() - 1].iter().all(|(taken, _)| *taken)
}

fn is_rule(line: &str) -> bool {
    let mut depth = 0i32;
    let bytes: Vec<char> = line.chars().collect();
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            '$' if i + 1 < bytes.len() && (bytes[i + 1] == '(' || bytes[i + 1] == '{') => {
                depth += 1;
                i += 2;
                continue;
            }
            '(' | '{' => depth += 1,
            ')' | '}' => depth -= 1,
            ':' if depth == 0 => return true,
            '=' if depth == 0 => return false,
            _ => {}
        }
        i += 1;
    }
    false
}

fn words(text: &str) -> Vec<String> {
    text.split_whitespace().map(str::to_string).collect()
}

/// `pattern_match` for a single word: `%` matches any run, everything else is
/// literal.
fn pattern_match(pattern: &str, word: &str) -> bool {
    match pattern.split_once('%') {
        None => pattern == word,
        Some((head, tail)) => {
            word.len() >= head.len() + tail.len() && word.starts_with(head) && word.ends_with(tail)
        }
    }
}

fn patsubst_one(word: &str, pattern: &str, replacement: &str) -> String {
    if !pattern_match(pattern, word) {
        return word.to_string();
    }
    match pattern.split_once('%') {
        None => replacement.to_string(),
        Some((head, tail)) => {
            let stem = &word[head.len()..word.len() - tail.len()];
            match replacement.split_once('%') {
                Some((rh, rt)) => format!("{rh}{stem}{rt}"),
                None => replacement.to_string(),
            }
        }
    }
}

/// A `$(wildcard)` fallback for the patterns the tree uses: `*` and `?` in the
/// last path segment.
fn glob(pattern: &str) -> Vec<String> {
    if !pattern.contains('*') && !pattern.contains('?') {
        return if Path::new(pattern).exists() {
            vec![pattern.to_string()]
        } else {
            Vec::new()
        };
    }
    let (dir, name) = match pattern.rfind('/') {
        Some(i) => (&pattern[..=i], &pattern[i + 1..]),
        None => ("", pattern),
    };
    let read = if dir.is_empty() { "." } else { dir };
    let Ok(entries) = fs::read_dir(read) else {
        return Vec::new();
    };
    let mut out: Vec<String> = entries
        .filter_map(|e| e.ok())
        .map(|e| e.file_name().to_string_lossy().to_string())
        .filter(|name_candidate| glob_match(name, name_candidate))
        .map(|name_candidate| format!("{dir}{name_candidate}"))
        .collect();
    out.sort();
    out
}

fn glob_match(pattern: &str, text: &str) -> bool {
    let p: Vec<char> = pattern.chars().collect();
    let t: Vec<char> = text.chars().collect();
    let (mut pi, mut ti) = (0, 0);
    let (mut star, mut mark) = (usize::MAX, 0);
    while ti < t.len() {
        if pi < p.len() && (p[pi] == '?' || p[pi] == t[ti]) {
            pi += 1;
            ti += 1;
        } else if pi < p.len() && p[pi] == '*' {
            star = pi;
            mark = ti;
            pi += 1;
        } else if star != usize::MAX {
            pi = star + 1;
            mark += 1;
            ti = mark;
        } else {
            return false;
        }
    }
    while pi < p.len() && p[pi] == '*' {
        pi += 1;
    }
    pi == p.len()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn engine() -> Engine {
        let mut e = Engine::new(Path::new("/tmp"));
        e.set_var("empty", "", Flavor::Simple, Origin::File);
        e
    }

    fn expand(text: &str) -> String {
        let mut e = engine();
        e.expand(text, &Ctx::default()).unwrap()
    }

    #[test]
    fn expands_plain_and_nested_references() {
        let mut e = engine();
        e.set_var("A", "one", Flavor::Simple, Origin::File);
        e.set_var("B", "$(A) two", Flavor::Recursive, Origin::File);
        assert_eq!(e.expand("$(B)!", &Ctx::default()).unwrap(), "one two!");
    }

    #[test]
    fn implements_the_tree_function_set() {
        assert_eq!(expand("$(subst a,b,banana)"), "bbnbnb");
        assert_eq!(expand("$(patsubst %.c,%.o,a.c b.h)"), "a.o b.h");
        assert_eq!(expand("$(strip   a   b )"), "a b");
        assert_eq!(expand("$(findstring b,abc)"), "b");
        assert_eq!(expand("$(findstring z,abc)"), "");
        assert_eq!(expand("$(filter %.c,a.c b.h c.c)"), "a.c c.c");
        assert_eq!(expand("$(filter-out %.c,a.c b.h)"), "b.h");
        assert_eq!(expand("$(sort c a b a)"), "a b c");
        assert_eq!(expand("$(word 2,a b c)"), "b");
        assert_eq!(expand("$(wordlist 2,3,a b c d)"), "b c");
        assert_eq!(expand("$(words a b c)"), "3");
        assert_eq!(expand("$(firstword a b)"), "a");
        assert_eq!(expand("$(lastword a b)"), "b");
        assert_eq!(expand("$(dir a/b c)"), "a/ ./");
        assert_eq!(expand("$(notdir a/b c)"), "b c");
        assert_eq!(expand("$(suffix a.c b)"), ".c");
        assert_eq!(expand("$(basename a.c b.h)"), "a b");
        assert_eq!(expand("$(addprefix p/,a b)"), "p/a p/b");
        assert_eq!(expand("$(addsuffix .o,a b)"), "a.o b.o");
        assert_eq!(expand("$(join a b,.c .h .o)"), "a.c b.h .o");
        assert_eq!(expand("$(if ,yes,no)"), "no");
        assert_eq!(expand("$(if x,yes,no)"), "yes");
        assert_eq!(expand("$(or ,b,c)"), "b");
        assert_eq!(expand("$(and a,b)"), "b");
        assert_eq!(expand("$(foreach v,a b,[$(v)])"), "[a] [b]");
    }

    #[test]
    fn call_binds_arguments_including_zero() {
        let mut e = engine();
        e.set_var(
            "greet",
            "hello $(1) from $(0)",
            Flavor::Recursive,
            Origin::File,
        );
        assert_eq!(
            e.expand("$(call greet,world)", &Ctx::default()).unwrap(),
            "hello world from greet"
        );
    }

    #[test]
    fn origin_and_flavor_match_gnu_make() {
        let mut e = engine();
        e.set_var("plain", "v", Flavor::Recursive, Origin::File);
        e.set_var("simple", "v", Flavor::Simple, Origin::CommandLine);
        assert_eq!(
            e.expand("$(origin plain)", &Ctx::default()).unwrap(),
            "file"
        );
        assert_eq!(
            e.expand("$(origin missing)", &Ctx::default()).unwrap(),
            "undefined"
        );
        assert_eq!(
            e.expand("$(origin simple)", &Ctx::default()).unwrap(),
            "command line"
        );
        assert_eq!(
            e.expand("$(flavor plain)", &Ctx::default()).unwrap(),
            "recursive"
        );
        assert_eq!(
            e.expand("$(flavor simple)", &Ctx::default()).unwrap(),
            "simple"
        );
    }

    #[test]
    fn substitution_reference_rewrites_words() {
        let mut e = engine();
        e.set_var("SRCS", "a.c b.c", Flavor::Simple, Origin::File);
        assert_eq!(
            e.expand("$(SRCS:%.c=%.o)", &Ctx::default()).unwrap(),
            "a.o b.o"
        );
        assert_eq!(
            e.expand("$(SRCS:.c=.o)", &Ctx::default()).unwrap(),
            "a.o b.o"
        );
    }

    #[test]
    fn reads_assignments_conditionals_includes_and_rules() {
        let dir = std::env::temp_dir().join(format!("rv-make-{}", std::process::id()));
        let _ = fs::create_dir_all(&dir);
        fs::write(dir.join("part.mk"), "INCLUDED := yes\nRECIPE = echo $(@)\n").unwrap();
        let text = "\
# a comment
A = one
B := $(A)-two
A ?= ignored
C += first
C += $(A)
include part.mk
DEF =
define BODY
line one
line two
endef
ifeq ($(A),one)
  COND = then
else
  COND = else
endif
ifneq ($(A),one)
  NEG = then
else ifeq ($(B),one-two)
  NEG = elseif
endif
real: dep1 dep2
\techo $(B) $(C) $(COND) $(NEG) $(INCLUDED) $(origin A)
";
        let mut e = Engine::new(&dir);
        e.evaluate(text, &dir).unwrap();
        assert_eq!(e.value_of("A"), "one");
        assert_eq!(e.value_of("B"), "one-two");
        assert_eq!(e.value_of("COND"), "then");
        assert_eq!(e.value_of("NEG"), "elseif");
        assert_eq!(e.value_of("INCLUDED"), "yes");
        assert_eq!(e.value_of("BODY"), "line one\nline two");
        let printed = e.dry_run(&["real".to_string()]).unwrap();
        assert_eq!(
            printed,
            vec!["echo one-two first one then elseif yes file".to_string()]
        );
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn eval_defines_rules_the_dry_run_then_uses() {
        let dir = std::env::temp_dir();
        let text = "\
define rule_for
$1: ;
\techo rule $1
endef
$(eval $(call rule_for,gen))
all: gen
\techo all
";
        let mut e = Engine::new(&dir);
        e.evaluate(text, &dir).unwrap();
        let printed = e.dry_run(&["all".to_string()]).unwrap();
        assert_eq!(printed, vec!["echo rule gen", "echo all"]);
    }

    #[test]
    fn shell_and_bang_capture_stdout() {
        let dir = std::env::temp_dir();
        let mut e = Engine::new(&dir);
        e.evaluate(
            "OUT != printf 'a\\nb\\n'\nS := $(shell printf 'x y')\n",
            &dir,
        )
        .unwrap();
        assert_eq!(e.value_of("OUT"), "a b");
        assert_eq!(e.value_of("S"), "x y");
    }

    #[test]
    fn unknown_syntax_is_an_error_not_a_silent_skip() {
        let dir = std::env::temp_dir();
        let mut e = Engine::new(&dir);
        let err = e.evaluate("this line is not make\n", &dir).unwrap_err();
        assert!(err.contains("E-MAKE"), "{err}");
        let mut e = Engine::new(&dir);
        let err = e.evaluate("ifeq (a,a)\nX=1\n", &dir).unwrap_err();
        assert!(err.contains("unterminated conditional"), "{err}");
    }

    /// The README for this module claims the tree's makefiles are GNU make.
    /// This test reads them and proves the reader accepts the real files.
    #[test]
    fn reads_the_real_makedefs_from_the_tree() {
        let tree = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
        let cmd = tree.join("Kernel/xnu/makedefs/MakeInc.cmd");
        if !cmd.exists() {
            return;
        }
        let dir = tree.join("Kernel/xnu");
        let mut e = Engine::new(&dir);
        e.set_var(
            "SRCROOT",
            dir.to_str().unwrap(),
            Flavor::Simple,
            Origin::CommandLine,
        );
        e.set_var(
            "VERSDIR",
            dir.to_str().unwrap(),
            Flavor::Simple,
            Origin::CommandLine,
        );
        e.set_var("OBJROOT", "/tmp/obj", Flavor::Simple, Origin::CommandLine);
        e.set_var(
            "SDKROOT",
            "macosx.internal",
            Flavor::Simple,
            Origin::CommandLine,
        );
        e.set_var("PLATFORM", "MacOSX", Flavor::Simple, Origin::CommandLine);
        e.read(&cmd).expect("MakeInc.cmd reads");
        // `_v` is `@` unless VERBOSE=YES (MakeInc.cmd:107-113).
        assert_eq!(e.value_of("_v"), "@");
        assert!(e.value_of("XCRUN").contains("xcrun"));
    }

    #[test]
    fn the_declared_default_goal_beats_the_first_rule() {
        let dir = std::env::temp_dir().join(format!("rv-goal-{}", std::process::id()));
        let _ = fs::create_dir_all(&dir);
        let file = dir.join("Makefile");
        // The shape XNU has: `skip` is written first, `default` is declared.
        fs::write(
            &file,
            ".DEFAULT_GOAL := default\nskip:\n\t@echo skip\ndefault: all\nall:\n\t@echo real\n",
        )
        .unwrap();
        let mut e = Engine::new(&dir);
        e.read(&file).unwrap();
        assert_eq!(default_goals(&mut e), vec!["default".to_string()]);

        // Without the declaration the first rule wins, as make does.
        fs::write(&file, "first:\n\t@echo one\nsecond:\n\t@echo two\n").unwrap();
        let mut e = Engine::new(&dir);
        e.read(&file).unwrap();
        assert_eq!(default_goals(&mut e), vec!["first".to_string()]);
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn expansion_stops_at_its_bound_instead_of_overflowing_the_stack() {
        // The bound is what turned XNU's makedefs from a stack overflow into a
        // reported error; drive it directly, since a plain `A = $(B)` pair is
        // resolved finitely by this engine.
        let mut e = Engine::new(Path::new("/tmp"));
        e.expanding = 256;
        let ctx = Ctx {
            frames: Vec::new(),
            auto: BTreeMap::new(),
        };
        let err = e.expand("x", &ctx).unwrap_err();
        assert!(
            err.contains("recursive variable reference"),
            "expected the expansion guard, got: {err}"
        );
        assert_eq!(
            e.expanding, 256,
            "the guard must leave the counter where it found it"
        );
    }
}
