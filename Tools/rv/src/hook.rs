// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Build hooks, S01 contract version 1. A component whose build is not a list
//! of sources names a `hook`: a Rust host tool that rv builds for `host`, then
//! runs as `<hook> --request build/<target>/<name>/request.json`. The hook
//! writes `<out>/plan.json` and runs nothing; rv turns the plan into ninja
//! edges. The hook must be deterministic, so rv runs it twice and compares the
//! plan bytes.
//!
//! What the contract leaves to rv: `out` is `build/<target>/<name>/`, and
//! every path a plan writes lies under it; a `compile` step's object is
//! `<out>/obj/<source relative to out>.o`, or `<out>/obj/src/<source relative
//! to src>.o` for a source outside `out`, which is what `link` inputs name;
//! `install.to` is relative to the per-build sysroot.

use crate::flags::{Target, SYSROOT};
use crate::ninja::{esc, shell_words};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::process::Command;

pub const CONTRACT: u32 = 1;

/// The request, field for field as S01 lists it.
#[derive(Serialize)]
pub struct Request {
    pub version: u32,
    pub component: String,
    pub target: String,
    pub config: String,
    pub board: String,
    pub src: PathBuf,
    pub out: PathBuf,
    pub tools: BTreeMap<String, PathBuf>,
}

#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Plan {
    pub version: u32,
    pub inputs: Vec<PathBuf>,
    pub generate: Vec<Generate>,
    pub compile: Vec<Compile>,
    pub link: Vec<Link>,
    pub install: Vec<Install>,
}

#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Generate {
    pub outputs: Vec<PathBuf>,
    pub inputs: Vec<PathBuf>,
    pub argv: Vec<String>,
}

#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Compile {
    pub source: PathBuf,
    pub lang: String,
    pub flags: Vec<String>,
}

#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Link {
    pub output: PathBuf,
    pub inputs: Vec<PathBuf>,
    pub argv: Vec<String>,
}

#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Install {
    pub from: PathBuf,
    pub to: PathBuf,
}

/// The request's `tools`: contract name and the program rv resolves it to on
/// PATH. A tool that is not on PATH is left out, and a hook that needs it says
/// so; Apple ld64 and xnu-config do not exist before W1.
const TOOLS: &[(&str, &str)] = &[
    ("cc", "clang"),
    ("ld", "ld64.lld"),
    ("ld64", "ld64"),
    ("mig", "mig"),
    ("byacc", "byacc"),
    ("unifdef", "unifdef"),
    ("config", "xnu-config"),
];

pub fn tools() -> BTreeMap<String, PathBuf> {
    let path = std::env::var_os("PATH").unwrap_or_default();
    let mut found = BTreeMap::new();
    for (name, program) in TOOLS {
        if let Some(hit) = std::env::split_paths(&path)
            .map(|dir| dir.join(program))
            .find(|p| is_executable(p))
        {
            found.insert(name.to_string(), hit);
        }
    }
    found
}

fn is_executable(path: &Path) -> bool {
    use std::os::unix::fs::PermissionsExt;
    std::fs::metadata(path)
        .map(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
        .unwrap_or(false)
}

/// The board a target boots on (S05): the arm64 virtual board of ADR-11, none
/// for x86_64.
pub fn board(target: &Target) -> &'static str {
    if target.arch == "arm64" {
        "RVVIRT"
    } else {
        "none"
    }
}

/// Writes the request, runs the hook twice and returns the plan it wrote.
pub fn run(name: &str, hook: &Path, request: &Request) -> Result<Plan, String> {
    std::fs::create_dir_all(&request.out)
        .map_err(|e| format!("error: create {}: {e}", request.out.display()))?;
    let request_path = request.out.join("request.json");
    let mut json = serde_json::to_string_pretty(request).map_err(|e| e.to_string())?;
    json.push('\n');
    std::fs::write(&request_path, json)
        .map_err(|e| format!("error: write {}: {e}", request_path.display()))?;
    let plan_path = request.out.join("plan.json");
    let first = invoke(name, hook, &request_path, &plan_path)?;
    let second = invoke(name, hook, &request_path, &plan_path)?;
    if first != second {
        let at = first
            .iter()
            .zip(&second)
            .position(|(a, b)| a != b)
            .unwrap_or(first.len().min(second.len()));
        return Err(format!(
            "error: E-HOOK-DETERMINISM: {name}: {} wrote two different plans for one request (first difference at byte {at} of {})",
            hook.display(),
            plan_path.display()
        ));
    }
    let plan: Plan = serde_json::from_slice(&first)
        .map_err(|e| format!("error: E-HOOK-PLAN: {name}: {}: {e}", plan_path.display()))?;
    if plan.version != CONTRACT {
        return Err(format!(
            "error: E-HOOK-PLAN: {name}: plan version {} is not contract version {CONTRACT}",
            plan.version
        ));
    }
    Ok(plan)
}

fn invoke(name: &str, hook: &Path, request: &Path, plan: &Path) -> Result<Vec<u8>, String> {
    let status = Command::new(hook)
        .arg("--request")
        .arg(request)
        .status()
        .map_err(|e| format!("error: E-HOOK: {name}: cannot run {}: {e}", hook.display()))?;
    if !status.success() {
        return Err(format!(
            "error: E-HOOK: {name}: {} failed with {status}",
            hook.display()
        ));
    }
    std::fs::read(plan).map_err(|e| {
        format!(
            "error: E-HOOK-PLAN: {name}: the hook wrote no {}: {e}",
            plan.display()
        )
    })
}

/// The ninja rules plan edges use; written once per file.
pub const RULES: &str = "rule hook_step\n  command = $argv\n\
                         rule install\n  command = cp $in $out\n";

/// One plan as ninja edges. `cflags` is the manifest's `[flags.<target>]`
/// for the component, appended after the plan's own flags.
pub fn edges(
    name: &str,
    plan: &Plan,
    src: &Path,
    out: &Path,
    cflags: &str,
) -> Result<String, String> {
    let bad = |why: String| format!("error: E-HOOK-PLAN: {name}: {why}");
    let inside = |p: &Path, what: &str| {
        if p.is_absolute() && p.starts_with(out) {
            Ok(())
        } else {
            Err(bad(format!(
                "{what} {} is not under {}",
                p.display(),
                out.display()
            )))
        }
    };
    let mut text = String::new();
    for g in &plan.generate {
        for o in &g.outputs {
            inside(o, "generate output")?;
        }
        text.push_str(&format!(
            "build {}: hook_step {}\n  argv = {}\n",
            paths(&g.outputs),
            paths(&g.inputs),
            shell_words(&g.argv)
        ));
    }
    for c in &plan.compile {
        let rule = match c.lang.as_str() {
            "c" => "cc",
            "c++" => "cxx",
            "objective-c" => "objc",
            "objective-c++" => "objcxx",
            "assembler" | "assembler-with-cpp" => "as",
            other => {
                return Err(bad(format!(
                    "unknown lang '{other}' for {}",
                    c.source.display()
                )))
            }
        };
        let obj = object(&c.source, src, out).ok_or_else(|| {
            bad(format!(
                "compile source {} is under neither src nor out",
                c.source.display()
            ))
        })?;
        let flags = [shell_words(&c.flags), cflags.to_string()]
            .into_iter()
            .filter(|f| !f.is_empty())
            .collect::<Vec<_>>()
            .join(" ");
        text.push_str(&format!(
            "build {}: {rule} {}\n  cflags = {flags}\n",
            esc(&obj.display().to_string()),
            esc(&c.source.display().to_string())
        ));
    }
    for l in &plan.link {
        inside(&l.output, "link output")?;
        text.push_str(&format!(
            "build {}: hook_step {}\n  argv = {}\n",
            esc(&l.output.display().to_string()),
            paths(&l.inputs),
            shell_words(&l.argv)
        ));
    }
    for i in &plan.install {
        let safe = i.to.is_relative()
            && i.to
                .components()
                .all(|c| matches!(c, std::path::Component::Normal(_)));
        if !safe {
            return Err(bad(format!(
                "install destination {} must be relative to the sysroot",
                i.to.display()
            )));
        }
        text.push_str(&format!(
            "build {}: install {}\n",
            esc(&Path::new(SYSROOT).join(&i.to).display().to_string()),
            esc(&i.from.display().to_string())
        ));
    }
    Ok(text)
}

/// The generator edge that re-runs the hooks when a plan input changes
/// (S01): `rv build --ninja-only` rewrites build.ninja, only when its bytes
/// change, so `restat` keeps ninja from rebuilding what did not move.
pub fn regen(command: &[String], inputs: &[PathBuf], hooks: &[PathBuf]) -> String {
    format!(
        "rule rv_regen\n  command = {}\n  generator = 1\n  restat = 1\n\
         build build.ninja: rv_regen {} | {}\n",
        shell_words(command),
        paths(inputs),
        paths(hooks)
    )
}

fn object(source: &Path, src: &Path, out: &Path) -> Option<PathBuf> {
    let rel = match source.strip_prefix(out) {
        Ok(rel) => rel.to_path_buf(),
        Err(_) => Path::new("src").join(source.strip_prefix(src).ok()?),
    };
    let mut obj = out.join("obj").join(rel).into_os_string();
    obj.push(".o");
    Some(PathBuf::from(obj))
}

fn paths(list: &[PathBuf]) -> String {
    list.iter()
        .map(|p| esc(&p.display().to_string()))
        .collect::<Vec<_>>()
        .join(" ")
}

#[cfg(test)]
mod tests {
    use super::*;

    fn plan(json: &str) -> Plan {
        serde_json::from_str(json).expect("plan parses")
    }

    const OUT: &str = "/b/x86_64-ravynos/xnu";

    #[test]
    fn each_plan_step_becomes_its_edge() {
        let p = plan(
            r#"{"version": 1, "inputs": ["/b/x86_64-ravynos/xnu/src/a.y"],
                "generate": [{"outputs": ["/b/x86_64-ravynos/xnu/parsers/a.cpp"],
                              "inputs": ["/b/x86_64-ravynos/xnu/src/a.y"],
                              "argv": ["/t/byacc", "-p", "A x", "-o", "/b/x86_64-ravynos/xnu/parsers/a.cpp"]}],
                "compile": [{"source": "/b/x86_64-ravynos/xnu/parsers/a.cpp", "lang": "c++", "flags": ["-DKERNEL"]},
                            {"source": "/b/x86_64-ravynos/xnu/src/osfmk/k.c", "lang": "c", "flags": []}],
                "link": [{"output": "/b/x86_64-ravynos/xnu/kernel.RELEASE",
                          "inputs": ["/b/x86_64-ravynos/xnu/obj/parsers/a.cpp.o"],
                          "argv": ["/t/ld64", "-kernel"]}],
                "install": [{"from": "/b/x86_64-ravynos/xnu/src/bsd/sys/x.h", "to": "usr/include/sys/x.h"}]}"#,
        );
        let out = Path::new(OUT);
        let text = edges("xnu", &p, &out.join("src"), out, "-O2").unwrap();
        for line in [
            "build /b/x86_64-ravynos/xnu/parsers/a.cpp: hook_step /b/x86_64-ravynos/xnu/src/a.y\n  argv = /t/byacc -p 'A x' -o",
            "build /b/x86_64-ravynos/xnu/obj/parsers/a.cpp.o: cxx /b/x86_64-ravynos/xnu/parsers/a.cpp\n  cflags = -DKERNEL -O2\n",
            "build /b/x86_64-ravynos/xnu/obj/src/osfmk/k.c.o: cc ",
            "build /b/x86_64-ravynos/xnu/kernel.RELEASE: hook_step /b/x86_64-ravynos/xnu/obj/parsers/a.cpp.o\n  argv = /t/ld64 -kernel\n",
            "build sysroot/usr/include/sys/x.h: install /b/x86_64-ravynos/xnu/src/bsd/sys/x.h\n",
        ] {
            assert!(text.contains(line), "missing {line:?} in {text}");
        }
    }

    /// A hook plans; it may not aim a step at a file outside its own `out`,
    /// or install outside the sysroot.
    #[test]
    fn a_plan_that_writes_outside_out_is_refused() {
        let out = Path::new(OUT);
        let escape = plan(
            r#"{"version": 1, "inputs": [], "compile": [], "link": [], "install": [],
                "generate": [{"outputs": ["/etc/passwd"], "inputs": [], "argv": ["true"]}]}"#,
        );
        let err = edges("xnu", &escape, out, out, "").unwrap_err();
        assert!(
            err.contains("E-HOOK-PLAN") && err.contains("/etc/passwd"),
            "{err}"
        );
        let up = plan(
            r#"{"version": 1, "inputs": [], "generate": [], "compile": [], "link": [],
                "install": [{"from": "/b/x.h", "to": "../../x.h"}]}"#,
        );
        let err = edges("xnu", &up, out, out, "").unwrap_err();
        assert!(err.contains("relative to the sysroot"), "{err}");
    }

    #[test]
    fn a_plan_key_outside_the_contract_is_refused() {
        let err = serde_json::from_str::<Plan>(
            r#"{"version": 1, "inputs": [], "generate": [], "compile": [], "link": [],
                "install": [], "installhdrs": []}"#,
        )
        .unwrap_err();
        assert!(err.to_string().contains("unknown field"), "{err}");
    }

    /// The request carries exactly the contract's fields, and a hook that
    /// writes the same plan twice is accepted.
    #[test]
    fn the_request_holds_the_contract_fields() {
        let dir = std::env::temp_dir().join(format!("rv-hook-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let hook = dir.join("hook");
        std::fs::write(
            &hook,
            "#!/bin/sh\nd=$(dirname \"$2\")\nprintf '{\"version\": 1, \"inputs\": [], \"generate\": [], \"compile\": [], \"link\": [], \"install\": []}' >\"$d/plan.json\"\n",
        )
        .unwrap();
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&hook, std::fs::Permissions::from_mode(0o755)).unwrap();
        let request = Request {
            version: CONTRACT,
            component: String::from("xnu"),
            target: String::from("x86_64-ravynos"),
            config: String::from("RELEASE"),
            board: String::from("none"),
            src: dir.join("src"),
            out: dir.join("out"),
            tools: BTreeMap::from([(String::from("cc"), PathBuf::from("/usr/bin/clang"))]),
        };
        let plan = run("xnu", &hook, &request).expect("a deterministic hook");
        assert!(plan.link.is_empty());
        let written: serde_json::Value =
            serde_json::from_slice(&std::fs::read(dir.join("out/request.json")).unwrap()).unwrap();
        let keys: Vec<&String> = written.as_object().unwrap().keys().collect();
        assert_eq!(
            keys,
            [
                "board",
                "component",
                "config",
                "out",
                "src",
                "target",
                "tools",
                "version"
            ]
        );
        std::fs::remove_dir_all(&dir).ok();
    }
}
