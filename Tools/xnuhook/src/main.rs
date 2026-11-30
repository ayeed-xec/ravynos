// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The `xnu` build hook (SYSTEM-DESIGN.md S05), following the S01 hook
//! contract, version 1: `xnuhook --request <request.json>` reads the request
//! and writes `<out>/plan.json`. The hook only plans; ninja runs the plan's
//! edges, among them `xnuhook --post`, the grammars' text post-steps.
//!
//! The plan covers the steps written so far, which are the byacc parsers
//! (ADR-17). Configure, the system-call generators, mig, compile, link and
//! install are not planned yet (README.md); the manifest says
//! `state = "incomplete"`.

mod parsers;
mod vendors;

use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

const CONTRACT: u32 = 1;

/// The request, field for field as S01 lists it; rv writes every field.
#[allow(dead_code)] // config and board select steps not planned yet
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

#[derive(Debug, Serialize)]
struct Plan {
    version: u32,
    inputs: Vec<PathBuf>,
    generate: Vec<Generate>,
    compile: Vec<serde_json::Value>,
    link: Vec<serde_json::Value>,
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
        compile: Vec::new(),
        link: Vec::new(),
        install: Vec::new(),
    })
}

fn run(request: &Path) -> Result<PathBuf, String> {
    let text = std::fs::read_to_string(request)
        .map_err(|e| format!("E-HOOK-REQUEST: cannot read {}: {e}", request.display()))?;
    let req: Request = serde_json::from_str(&text)
        .map_err(|e| format!("E-HOOK-REQUEST: {}: {e}", request.display()))?;
    let plan = plan(&req, request)?;
    std::fs::create_dir_all(&req.out)
        .map_err(|e| format!("E-HOOK-PLAN: cannot create {}: {e}", req.out.display()))?;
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
        _ => {
            eprintln!("usage: xnuhook --request <request.json>");
            eprintln!("       xnuhook --post <grammar> <parser> <output> <from> <to>");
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
        let err = plan(&request(2, "xnu"), path).unwrap_err();
        assert!(err.starts_with("E-HOOK-VERSION"), "{err}");
        let err = plan(&request(CONTRACT, "libhello"), path).unwrap_err();
        assert!(err.starts_with("E-HOOK-COMPONENT"), "{err}");
    }
}
