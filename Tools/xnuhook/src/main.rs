// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The `xnu` build hook (SYSTEM-DESIGN.md S05), following the S01 hook
//! contract, version 2: `xnuhook --request <request.json>` reads the request
//! and writes `<out>/plan.json`. The hook only plans; ninja runs the plan's
//! edges, among them `xnuhook --post`, the grammars' text post-steps.
//!
//! The plan covers the steps written so far, which are the byacc parsers
//! (ADR-17) and the exported-header layout. Each remaining step has its own
//! module, and a module that writes no edge yet says so in its own docs;
//! README.md lists them and the manifest says `state = "incomplete"` until
//! the link is planned.

mod assym;
mod boards;
mod compile;
mod configure;
mod exporthdrs;
mod features;
mod libsyscall;
mod link;
mod migdefs;
mod parsers;
mod syscalls;
mod vendors;
mod version;

use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

const CONTRACT: u32 = 2;

/// The request, field for field as S01 lists it; rv writes every field.
#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
struct Request {
    version: u32,
    component: String,
    target: String,
    config: String,
    board: String,
    src: PathBuf,
    out: PathBuf,
    tools: BTreeMap<String, PathBuf>,
}

/// One `generate` edge: run `argv`, which reads `inputs` and writes `outputs`.
#[derive(Debug, Serialize, PartialEq, Eq)]
pub struct Generate {
    pub outputs: Vec<PathBuf>,
    pub inputs: Vec<PathBuf>,
    pub argv: Vec<String>,
}

/// One `compile` edge (S01): `source` built by `lang`'s rule with `flags` to
/// `<out>/obj/src/<source relative to src>.o`, or `...s` when `emit` is
/// `assembly`. The rule adds the target's flag table, which is why a step that
/// needs `-isysroot` and `--target` belongs here rather than in `generate`.
#[derive(Debug, Serialize, PartialEq, Eq)]
pub struct Compile {
    pub source: PathBuf,
    pub lang: String,
    pub flags: Vec<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub emit: Option<String>,
}

/// One `link` edge (S01): `argv` reads `inputs` and writes `output`.
#[derive(Debug, Serialize, PartialEq, Eq)]
pub struct Link {
    pub output: PathBuf,
    pub inputs: Vec<PathBuf>,
    pub argv: Vec<String>,
}

#[derive(Debug, Serialize)]
struct Plan {
    version: u32,
    inputs: Vec<PathBuf>,
    generate: Vec<Generate>,
    compile: Vec<Compile>,
    link: Vec<Link>,
    install: Vec<serde_json::Value>,
}

/// The plan for `req`, read from the file `request`.
fn plan(req: &Request, request: &Path) -> Result<Plan, String> {
    if req.version != CONTRACT {
        return Err(format!(
            "E-HOOK-VERSION: request version {} is not contract version {CONTRACT}",
            req.version
        ));
    }
    if req.component != "xnu" {
        return Err(format!(
            "E-HOOK-COMPONENT: xnuhook plans component xnu, not '{}'",
            req.component
        ));
    }
    check_build(req)?;
    let byacc = req
        .tools
        .get("byacc")
        .ok_or("E-HOOK-TOOL: the request names no byacc")?;
    let root = vendors::root(request, &req.target, &req.component)?;
    let manifest = root.join(vendors::MANIFEST);
    let source_root = vendors::source_root(&manifest, &req.component)?;
    let vendors = root.join("VENDORS");
    let vendor = vendors::entry(&vendors, &source_root)?;
    let pruned = vendors::pruned(&req.src, &source_root, &vendor)?;
    let hook = std::env::current_exe()
        .map_err(|e| format!("E-HOOK-PLAN: cannot find the xnuhook executable: {e}"))?;
    let generate = parsers::plan(&req.src, &req.out, byacc, &hook, &pruned)?;
    let mut generate = generate;
    generate.extend(exporthdrs::plan(&req.src, &req.out, &hook, &req.target)?);
    generate.extend(features::plan(
        &req.src,
        &req.out,
        &req.target,
        &req.config,
        &hook,
        &req.tools,
    )?);
    generate.extend(boards::plan(&req.src, &req.out, &req.target)?);
    generate.extend(migdefs::plan(
        &req.src,
        &req.out,
        &req.target,
        &hook,
        &req.tools,
    )?);
    let unifdef = req
        .tools
        .get("unifdef")
        .ok_or("E-HOOK-TOOL: the request names no unifdef")?;
    generate.extend(syscalls::plan(&req.src, &req.out, &hook, unifdef)?);
    generate.extend(libsyscall::plan(&req.src, &req.out, &req.target)?);
    generate.extend(configure::plan(
        &req.src,
        &req.out,
        &req.target,
        &req.tools,
    )?);
    generate.extend(version::plan(&req.src, &req.out, &req.target)?);
    let mut compile = compile::plan(&req.src, &req.out, &req.target, &req.board, &req.tools)?;
    // `assym.s` is compiled with the `osfmk` sources' own flags, taken from the
    // edge this plan already carries, and as a compile edge of its own so the
    // target's flag table reaches it exactly as it reaches every other source.
    let osfmk_flags = compile
        .iter()
        .find(|edge| edge.source.starts_with(req.src.join("osfmk")) && edge.lang == "c")
        .map(|edge| edge.flags.clone());
    if let Some(flags) = osfmk_flags {
        if let Some((edge, rewrite)) = assym::plan(&req.src, &req.out, &req.target, &flags, &hook)?
        {
            compile.push(edge);
            generate.push(rewrite);
        }
    }
    let link = link::plan(&req.out, &req.target, &req.config, &compile, &req.tools)?;
    // The grammars re-run the hook too; the parsers and the hook itself are
    // inputs of its edges only, which ninja rebuilds without a new plan.
    let mut inputs = vec![vendors, manifest];
    for input in generate.iter().flat_map(|g| &g.inputs) {
        if input.starts_with(&req.src) && !inputs.contains(input) {
            inputs.push(input.clone());
        }
    }
    Ok(Plan {
        version: CONTRACT,
        inputs,
        generate,
        compile,
        link,
        install: Vec::new(),
    })
}

/// XNU builds as RELEASE or DEVELOPMENT, and the board is the one rv sends
/// for the target (S05): the arm64 virtual board of ADR-11, none for x86_64.
/// `boards::defines` turns it into the `-D` flags the compile edges carry.
fn check_build(req: &Request) -> Result<(), String> {
    if !matches!(req.config.as_str(), "RELEASE" | "DEVELOPMENT") {
        return Err(format!(
            "E-HOOK-REQUEST: config '{}' is not RELEASE or DEVELOPMENT",
            req.config
        ));
    }
    let board = match req.target.as_str() {
        "x86_64-ravynos" => "none",
        "arm64-ravynos" => "RVVIRT",
        other => {
            return Err(format!(
                "E-HOOK-REQUEST: xnu does not build for target '{other}'"
            ))
        }
    };
    if req.board != board {
        return Err(format!(
            "E-HOOK-REQUEST: board '{}' is not {board}, the board of {}",
            req.board, req.target
        ));
    }
    Ok(())
}

fn run(request: &Path) -> Result<PathBuf, String> {
    let text = std::fs::read_to_string(request)
        .map_err(|e| format!("E-HOOK-REQUEST: cannot read {}: {e}", request.display()))?;
    let req: Request = serde_json::from_str(&text)
        .map_err(|e| format!("E-HOOK-REQUEST: {}: {e}", request.display()))?;
    let plan = plan(&req, request)?;
    std::fs::create_dir_all(&req.out)
        .map_err(|e| format!("E-HOOK-PLAN: cannot create {}: {e}", req.out.display()))?;
    // ninja runs each edge's argv exactly as the plan gives it and no rule here
    // creates directories, so a fresh tree needs every output's parent made
    // now: parsers/libkern/c++ holds one of them.
    for edge in &plan.generate {
        for output in &edge.outputs {
            let Some(dir) = output.parent() else { continue };
            std::fs::create_dir_all(dir)
                .map_err(|e| format!("E-HOOK-PLAN: cannot create {}: {e}", dir.display()))?;
        }
    }
    let path = req.out.join("plan.json");
    let mut json = serde_json::to_string_pretty(&plan).map_err(|e| format!("E-HOOK-PLAN: {e}"))?;
    json.push('\n');
    std::fs::write(&path, json)
        .map_err(|e| format!("E-HOOK-PLAN: cannot write {}: {e}", path.display()))?;
    Ok(path)
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let done = match args.as_slice() {
        [flag, request] if flag == "--request" => {
            run(Path::new(request)).map(|path| println!("xnuhook: wrote {}", path.display()))
        }
        [flag, grammar, parser, output, from, to] if flag == "--post" => parsers::post(
            Path::new(grammar),
            Path::new(parser),
            Path::new(output),
            from,
            to,
        ),
        [flag, from, to] if flag == "--export" => {
            exporthdrs::export(Path::new(from), Path::new(to))
        }
        [flag, tree, out, component, sys, arch, unifdef] if flag == "--doconf" => features::doconf(
            Path::new(tree),
            &Path::new(out).join("config").join(component),
            component,
            sys,
            arch,
            Path::new(unifdef),
        ),
        [flag, tree, out, unifdef] if flag == "--syscalls" => {
            syscalls::generate(Path::new(tree), Path::new(out), Path::new(unifdef))
        }
        [flag, from, to] if flag == "--assym" => assym::generate(Path::new(from), Path::new(to)),
        _ => {
            eprintln!("usage: xnuhook --request <request.json>");
            eprintln!("       xnuhook --post <grammar> <parser> <output> <from> <to>");
            eprintln!("       xnuhook --export <header> <EXPORT_HDRS path>");
            eprintln!("       xnuhook --doconf <tree> <out> <component> <SYS> <cpu> <unifdef>");
            eprintln!("       xnuhook --syscalls <tree> <out> <unifdef>");
            eprintln!("       xnuhook --assym <genassym.o> <assym.s>");
            return ExitCode::from(2);
        }
    };
    match done {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("error: {e}");
            ExitCode::FAILURE
        }
    }
}

/// A directory of its own for each unit test and test run, under the cargo
/// target directory the test binary was built in, which is generated and
/// never shared with the tree. A reused pid cannot hand a later run an old
/// directory: the name also holds the time the process first asked. Nothing
/// deletes it (AGENTS.md).
#[cfg(test)]
pub(crate) fn test_dir(test: &str) -> PathBuf {
    static RUN: std::sync::OnceLock<u128> = std::sync::OnceLock::new();
    let run = RUN.get_or_init(|| {
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or_default()
    });
    let exe = std::env::current_exe().expect("the test binary has a path");
    // <target>/<profile>/deps/<binary>
    let profile = exe
        .ancestors()
        .nth(2)
        .expect("the test binary lies under <target>/<profile>/deps");
    profile
        .join("tmp")
        .join(format!("xnuhook-unit-{}-{run}-{test}", std::process::id()))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The hook answers only a contract-v1 request for xnu.
    #[test]
    fn another_version_or_component_is_refused() {
        let request = |version, component: &str| Request {
            version,
            component: component.to_string(),
            target: String::from("x86_64-ravynos"),
            config: String::from("RELEASE"),
            board: String::from("none"),
            src: PathBuf::from("/r/Kernel/xnu"),
            out: PathBuf::from("/r/build/x86_64-ravynos/xnu"),
            tools: BTreeMap::new(),
        };
        let path = Path::new("/r/build/x86_64-ravynos/xnu/request.json");
        let err = plan(&request(CONTRACT + 1, "xnu"), path).unwrap_err();
        assert!(err.starts_with("E-HOOK-VERSION"), "{err}");
        let err = plan(&request(CONTRACT, "libhello"), path).unwrap_err();
        assert!(err.starts_with("E-HOOK-COMPONENT"), "{err}");
    }

    /// config is RELEASE or DEVELOPMENT and the board is the target's own;
    /// rv's own values pass on to the next check, the tools.
    #[test]
    fn a_config_or_board_rv_does_not_send_is_refused() {
        let request = |target: &str, config: &str, board: &str| Request {
            version: CONTRACT,
            component: String::from("xnu"),
            target: target.to_string(),
            config: config.to_string(),
            board: board.to_string(),
            src: PathBuf::new(),
            out: PathBuf::new(),
            tools: BTreeMap::new(),
        };
        let path = Path::new("/r/build/x86_64-ravynos/xnu/request.json");
        for (target, config, board, refusal) in [
            ("x86_64-ravynos", "DEBUG", "none", "config 'DEBUG'"),
            (
                "x86_64-ravynos",
                "RELEASE",
                "RVVIRT",
                "board 'RVVIRT' is not none",
            ),
            (
                "arm64-ravynos",
                "DEVELOPMENT",
                "none",
                "board 'none' is not RVVIRT",
            ),
            (
                "riscv64-ravynos",
                "RELEASE",
                "none",
                "target 'riscv64-ravynos'",
            ),
        ] {
            let err = plan(&request(target, config, board), path).unwrap_err();
            assert!(
                err.starts_with("E-HOOK-REQUEST") && err.contains(refusal),
                "{target} {config} {board}: {err}"
            );
        }
        for (target, config, board) in [
            ("x86_64-ravynos", "RELEASE", "none"),
            ("arm64-ravynos", "DEVELOPMENT", "RVVIRT"),
        ] {
            let err = plan(&request(target, config, board), path).unwrap_err();
            assert!(
                err.starts_with("E-HOOK-TOOL"),
                "{target} {config} {board}: {err}"
            );
        }
    }
}
