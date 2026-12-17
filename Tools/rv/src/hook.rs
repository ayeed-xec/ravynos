// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Build hooks, S01 contract version 1. A component whose build is not a list
//! of sources names a `hook`: a Rust host tool that rv builds for `host`, then
//! runs as `<hook> --request build/<target>/<name>/request.json`. The hook
//! writes `<out>/plan.json` and runs nothing; rv turns the plan into ninja
//! edges. The hook must be deterministic, so rv runs it twice and compares the
//! plan bytes; each run starts with no plan.json, so each plan read is one
//! that run wrote.
//!
//! What the contract leaves to rv: `out` is `build/<target>/<name>/`, and
//! every path a plan writes lies under it; a `compile` step's object is
//! `<out>/obj/<source relative to out>.o`, or `<out>/obj/src/<source relative
//! to src>.o` for a source outside `out`, which is what `link` inputs name;
//! `install.from` lies under `src` or `out`, and `install.to` is relative to
//! the component's part of the per-build sysroot, `sysroot/<name>/`, where
//! its dependents look. "Under" means the directory and then plain names:
//! no `.`, `..` or empty component, and no existing symlink on the way.
//!
//! Hooks are trusted build code from the tree. These checks catch a plan
//! that names the wrong place; they are not a sandbox, and a step's argv can
//! still write anywhere when ninja runs it.

use crate::flags::Target;
use crate::ninja::{esc, shell_words, sysroot_path};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::process::Command;

pub const CONTRACT: u32 = 2;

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
    /// `assembly` asks for `-S` output at `...s` instead of an object; absent
    /// is an object, which is every edge but the kernel's `assym.s`.
    #[serde(default)]
    pub emit: Option<String>,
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
/// PATH.
const TOOLS: &[(&str, &str)] = &[
    ("cc", "clang"),
    ("ld", "ld64.lld"),
    ("ld64", "ld64"),
    ("mig", "mig"),
    ("byacc", "byacc"),
    ("unifdef", "unifdef"),
    ("config", "xnu-config"),
];

pub fn tools(tree: &Path) -> BTreeMap<String, PathBuf> {
    tools_on(
        &std::env::var_os("PATH").unwrap_or_default(),
        crate::bootstrap::buildtools_bin(tree).as_deref(),
    )
}

/// Each tool found on `path`, then in the bootstrapped `buildtools` bin, as an
/// absolute path without `..` (S01: the request holds absolute paths), whatever
/// form the PATH entry had. Only the directory is resolved: the file keeps the
/// name it was found under, because `ld64.lld` picks its flavour from that name
/// and is a link to `lld`.
fn tools_on(path: &std::ffi::OsStr, bootstrap_bin: Option<&Path>) -> BTreeMap<String, PathBuf> {
    let mut found = BTreeMap::new();
    let dirs: Vec<PathBuf> = path_dirs(path)
        .chain(bootstrap_bin.map(Path::to_path_buf))
        .collect();
    for (name, program) in TOOLS {
        let hit = dirs
            .iter()
            .find(|dir| is_executable(&dir.join(program)))
            .and_then(|dir| std::fs::canonicalize(dir).ok())
            .map(|dir| dir.join(program));
        // Deviation from S01, which lists all seven: a tool that is not built
        // yet (ld64 and xnu-config before W1) is left out rather than given a
        // path that does not run, and a hook that needs it says so.
        if let Some(hit) = hit {
            found.insert(name.to_string(), hit);
        }
    }
    found
}

/// The directories of a PATH value; an empty entry is the current directory,
/// as in a shell.
fn path_dirs(path: &std::ffi::OsStr) -> impl Iterator<Item = PathBuf> + '_ {
    std::env::split_paths(path).map(|dir| {
        if dir.as_os_str().is_empty() {
            PathBuf::from(".")
        } else {
            dir
        }
    })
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
    set_aside(plan)?;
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

/// Moves a plan.json left by an earlier run to `plan.prev.json` beside it,
/// so the plan rv reads is one this run of the hook wrote. `out` is rv's own
/// output tree, where it rewrites request.json on every run; plan.json and
/// plan.prev.json are generated files of the same kind, so replacing the
/// older plan.prev.json replaces build output rv wrote, not a file of the
/// user's that AGENTS.md protects.
fn set_aside(plan: &Path) -> Result<(), String> {
    if !plan.exists() {
        return Ok(());
    }
    let prev = plan.with_extension("prev.json");
    std::fs::rename(plan, &prev)
        .map_err(|e| format!("error: move {} to {}: {e}", plan.display(), prev.display()))
}

/// The ninja rules plan edges use; written once per file.
pub const RULES: &str = "rule hook_step\n  command = $argv\n";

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
    let written = |p: &Path, what: &str| {
        if !inside(p, out) {
            Err(bad(format!(
                "{what} {} is not under {}",
                p.display(),
                out.display()
            )))
        } else if let Some(link) = p
            .ancestors()
            .take_while(|a| *a != out)
            .find(|a| a.is_symlink())
        {
            Err(bad(format!(
                "{what} {} passes through the symlink {}",
                p.display(),
                link.display()
            )))
        } else {
            Ok(())
        }
    };
    // Every word and path lands in build.ninja, where a newline would start
    // a statement of the hook's choosing.
    let words = plan
        .inputs
        .iter()
        .chain(
            plan.generate
                .iter()
                .flat_map(|g| g.outputs.iter().chain(&g.inputs)),
        )
        .chain(plan.compile.iter().map(|c| &c.source))
        .chain(
            plan.link
                .iter()
                .flat_map(|l| l.inputs.iter().chain([&l.output])),
        )
        .chain(plan.install.iter().flat_map(|i| [&i.from, &i.to]))
        .map(|p| p.to_string_lossy().into_owned())
        .chain(plan.generate.iter().flat_map(|g| g.argv.iter().cloned()))
        .chain(plan.compile.iter().flat_map(|c| c.flags.iter().cloned()))
        .chain(plan.link.iter().flat_map(|l| l.argv.iter().cloned()));
    for word in words {
        if word.chars().any(char::is_control) {
            return Err(bad(format!("{word:?} holds a control character")));
        }
    }
    let mut text = String::new();
    for g in &plan.generate {
        for o in &g.outputs {
            written(o, "generate output")?;
        }
        text.push_str(&format!(
            "build {}: hook_step {}\n  argv = {}\n",
            paths(&g.outputs)?,
            paths(&g.inputs)?,
            shell_words(&g.argv)?
        ));
    }
    // Exported and generated headers have to be in place before a source that
    // includes one is compiled. Upstream gets this from `exportheaders` being a
    // prerequisite of the build; here it is one phony target that every compile
    // edge takes as an order-only dependency, so the headers are staged first
    // without their timestamps having anything to do with a source's.
    let staged: Vec<PathBuf> = plan
        .generate
        .iter()
        .flat_map(|g| g.outputs.iter())
        .filter(|p| inside(p, &out.join("EXPORT_HDRS")) || p.extension().is_some_and(|e| e == "h"))
        .cloned()
        .collect();
    let stamp = out.join("exports.stamp");
    if !staged.is_empty() {
        text.push_str(&format!(
            "build {}: phony {}\n",
            esc(&stamp.display().to_string())?,
            paths(&staged)?
        ));
    }
    for c in &plan.compile {
        let rule = match (c.emit.as_deref(), c.lang.as_str()) {
            // `emit = "assembly"` asks for the preprocessor's output instead of
            // an object: a rule of its own, because it must keep the same
            // `$cflags` every other edge of the component is built with.
            (Some("assembly"), "c") => "ccs",
            (Some(other), _) => {
                return Err(bad(format!(
                    "unknown emit '{other}' for {}",
                    c.source.display()
                )))
            }
            (None, "c") => "cc",
            (None, "c++") => "cxx",
            (None, "objective-c") => "objc",
            (None, "objective-c++") => "objcxx",
            (None, "assembler") | (None, "assembler-with-cpp") => "as",
            (None, other) => {
                return Err(bad(format!(
                    "unknown lang '{other}' for {}",
                    c.source.display()
                )))
            }
        };
        let mut obj = object(&c.source, src, out).ok_or_else(|| {
            bad(format!(
                "compile source {} is under neither src nor out",
                c.source.display()
            ))
        })?;
        if c.emit.as_deref() == Some("assembly") {
            obj.set_extension("s");
        }
        let flags = [shell_words(&c.flags)?, cflags.to_string()]
            .into_iter()
            .filter(|f| !f.is_empty())
            .collect::<Vec<_>>()
            .join(" ");
        text.push_str(&format!(
            "build {}: {rule} {}{}\n  cflags = {flags}\n",
            esc(&obj.display().to_string())?,
            esc(&c.source.display().to_string())?,
            if staged.is_empty() {
                String::new()
            } else {
                format!(" || {}", esc(&stamp.display().to_string())?)
            }
        ));
    }
    for l in &plan.link {
        written(&l.output, "link output")?;
        text.push_str(&format!(
            "build {}: hook_step {}\n  argv = {}\n",
            esc(&l.output.display().to_string())?,
            paths(&l.inputs)?,
            shell_words(&l.argv)?
        ));
    }
    for i in &plan.install {
        if !inside(&i.from, src) && !inside(&i.from, out) {
            return Err(bad(format!(
                "install source {} is under neither src nor out",
                i.from.display()
            )));
        }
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
            "build {}: stage {}\n",
            esc(&installed(name, i))?,
            esc(&i.from.display().to_string())?
        ));
    }
    Ok(text)
}

/// The generator edge that re-runs the hooks when a plan input changes
/// (S01): `rv build --ninja-only` rewrites build.ninja, only when its bytes
/// change, so `restat` keeps ninja from rebuilding what did not move.
pub fn regen(command: &[String], inputs: &[PathBuf], hooks: &[PathBuf]) -> Result<String, String> {
    Ok(format!(
        "rule rv_regen\n  command = {}\n  generator = 1\n  restat = 1\n\
         build build.ninja: rv_regen {} | {}\n",
        shell_words(command)?,
        paths(inputs)?,
        paths(hooks)?
    ))
}

fn object(source: &Path, src: &Path, out: &Path) -> Option<PathBuf> {
    let rel = if inside(source, out) {
        source.strip_prefix(out).ok()?.to_path_buf()
    } else if inside(source, src) {
        Path::new("src").join(source.strip_prefix(src).ok()?)
    } else {
        return None;
    };
    let mut obj = out.join("obj").join(rel).into_os_string();
    obj.push(".o");
    Some(PathBuf::from(obj))
}

/// Whether `path` is `base` followed by plain names only. `starts_with`
/// accepts `<base>/../..`, and `components()` hides a `.`, so the text is
/// read.
fn inside(path: &Path, base: &Path) -> bool {
    let (Some(path), Some(base)) = (path.to_str(), base.to_str()) else {
        return false;
    };
    path.strip_prefix(base)
        .and_then(|rest| rest.strip_prefix('/'))
        .is_some_and(|rest| rest.split('/').all(|name| !matches!(name, "" | "." | "..")))
}

fn paths(list: &[PathBuf]) -> Result<String, String> {
    Ok(list
        .iter()
        .map(|p| esc(&p.display().to_string()))
        .collect::<Result<Vec<_>, _>>()?
        .join(" "))
}

/// Where an install step lands: the component's own part of the sysroot,
/// which is what its dependents' `-I` names (S01).
pub fn installed(name: &str, step: &Install) -> String {
    sysroot_path(name, &step.to.display().to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Writes an executable script from a child that has exited before the
    /// test runs it: a write fd held by the test thread could be inherited by
    /// another test's fork and make the exec fail with ETXTBSY.
    fn write_script(path: &Path, body: &str) {
        let wrote = Command::new("sh")
            .arg("-c")
            .arg("printf '%s' \"$2\" >\"$1\" && chmod 755 \"$1\"")
            .arg("sh")
            .arg(path)
            .arg(body)
            .status()
            .unwrap();
        assert!(wrote.success());
    }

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
            "build sysroot/xnu/usr/include/sys/x.h: stage /b/x86_64-ravynos/xnu/src/bsd/sys/x.h\n",
        ] {
            assert!(text.contains(line), "missing {line:?} in {text}");
        }
    }

    /// A hook plans; it may not aim a step at a file outside its own `out`,
    /// install from outside `src` or `out`, or install outside the sysroot.
    /// `starts_with` alone would let `<out>/../..` through.
    #[test]
    fn a_plan_that_writes_outside_out_is_refused() {
        let out = Path::new(OUT);
        let step = |key: &str, body: &str| {
            let mut steps = BTreeMap::from([
                ("generate", String::from("[]")),
                ("compile", String::from("[]")),
                ("link", String::from("[]")),
                ("install", String::from("[]")),
            ]);
            steps.insert(key, format!("[{body}]"));
            let steps: Vec<String> = steps.iter().map(|(k, v)| format!("\"{k}\": {v}")).collect();
            plan(&format!(
                "{{\"version\": 1, \"inputs\": [], {}}}",
                steps.join(", ")
            ))
        };
        for (key, body, why) in [
            (
                "generate",
                r#"{"outputs": ["/etc/passwd"], "inputs": [], "argv": ["true"]}"#,
                "/etc/passwd is not under",
            ),
            (
                "generate",
                r#"{"outputs": ["/b/x86_64-ravynos/xnu/../../../escaped"], "inputs": [], "argv": ["true"]}"#,
                "xnu/../../../escaped is not under",
            ),
            (
                "link",
                r#"{"output": "/b/x86_64-ravynos/xnu/./k", "inputs": [], "argv": ["true"]}"#,
                "xnu/./k is not under",
            ),
            (
                "compile",
                r#"{"source": "/b/x86_64-ravynos/xnu/../../../x.c", "lang": "c", "flags": []}"#,
                "under neither src nor out",
            ),
            (
                "install",
                r#"{"from": "/etc/hostname", "to": "usr/include/h"}"#,
                "install source /etc/hostname",
            ),
            (
                "install",
                r#"{"from": "/b/x86_64-ravynos/xnu/../../h", "to": "usr/include/h"}"#,
                "install source /b/x86_64-ravynos/xnu/../../h",
            ),
            (
                "install",
                r#"{"from": "/b/x86_64-ravynos/xnu/x.h", "to": "../../x.h"}"#,
                "relative to the sysroot",
            ),
            (
                "generate",
                r#"{"outputs": ["/b/x86_64-ravynos/xnu/g"], "inputs": [], "argv": ["true\nbuild evil: phony"]}"#,
                "control character",
            ),
        ] {
            let err = edges("xnu", &step(key, body), out, out, "").unwrap_err();
            assert!(
                err.contains("E-HOOK-PLAN") && err.contains(why),
                "{why}: {err}"
            );
        }
    }

    /// A declared output may not pass through a symlink under `out`, which
    /// would point the write somewhere else.
    #[test]
    fn an_output_through_a_symlink_is_refused() {
        let dir = std::env::temp_dir().join(format!("rv-hook-link-{}", std::process::id()));
        let out = dir.join("out");
        std::fs::create_dir_all(&out).unwrap();
        std::os::unix::fs::symlink(&dir, out.join("up")).unwrap();
        let p = plan(&format!(
            r#"{{"version": 1, "inputs": [], "compile": [], "link": [], "install": [],
                "generate": [{{"outputs": ["{}/up/x"], "inputs": [], "argv": ["true"]}}]}}"#,
            out.display()
        ));
        let err = edges("xnu", &p, &out, &out, "").unwrap_err();
        assert!(err.contains("symlink"), "{err}");
        std::fs::remove_dir_all(&dir).ok();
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

    /// Each run of the hook must write its own plan: a plan.json left by an
    /// earlier run is not the hook's answer, and a second run that writes
    /// nothing must not compare equal to the first.
    #[test]
    fn a_hook_that_writes_no_plan_is_refused() {
        let dir = std::env::temp_dir().join(format!("rv-hook-stale-{}", std::process::id()));
        let out = dir.join("out");
        std::fs::create_dir_all(&out).unwrap();
        let hook = dir.join("hook");
        // Writes a plan on its first run only.
        write_script(
            &hook,
            "#!/bin/sh\nd=$(dirname \"$2\")\n[ -e \"$d/ran\" ] && exit 0\n: >\"$d/ran\"\nprintf '{\"version\": 1, \"inputs\": [], \"generate\": [], \"compile\": [], \"link\": [], \"install\": []}' >\"$d/plan.json\"\n",
        );
        let request = Request {
            version: CONTRACT,
            component: String::from("xnu"),
            target: String::from("x86_64-ravynos"),
            config: String::from("RELEASE"),
            board: String::from("none"),
            src: dir.join("src"),
            out: out.clone(),
            tools: BTreeMap::new(),
        };
        let err = run("xnu", &hook, &request).unwrap_err();
        assert!(err.contains("wrote no"), "second run: {err}");
        // A plan.json from an earlier build, and a hook that writes nothing.
        std::fs::write(
            out.join("plan.json"),
            r#"{"version": 1, "inputs": [], "generate": [], "compile": [], "link": [], "install": []}"#,
        )
        .unwrap();
        let err = run("xnu", &hook, &request).unwrap_err();
        assert!(err.contains("wrote no"), "stale plan: {err}");
        std::fs::remove_dir_all(&dir).ok();
    }

    /// The request's tool paths are absolute even when PATH is not.
    #[test]
    fn tool_paths_are_absolute() {
        let dir = std::env::temp_dir().join(format!("rv-hook-tools-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let clang = dir.join("clang");
        std::fs::write(&clang, "").unwrap();
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&clang, std::fs::Permissions::from_mode(0o755)).unwrap();
        let cwd = std::env::current_dir().unwrap();
        let up = "../".repeat(cwd.components().count() - 1);
        let relative = format!("{up}{}", dir.strip_prefix("/").unwrap().display());
        let found = tools_on(std::ffi::OsStr::new(&relative), None);
        assert_eq!(
            found.get("cc"),
            Some(&std::fs::canonicalize(&clang).unwrap())
        );
        assert!(found["cc"].is_absolute() && !found["cc"].to_string_lossy().contains(".."));
        assert!(!found.contains_key("ld64"));
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn an_empty_path_entry_is_the_current_directory() {
        let dirs: Vec<PathBuf> = path_dirs(std::ffi::OsStr::new(":/usr/bin")).collect();
        assert_eq!(dirs, [PathBuf::from("."), PathBuf::from("/usr/bin")]);
    }

    #[test]
    fn a_tool_keeps_the_name_it_was_found_under() {
        let dir = std::env::temp_dir().join(format!("rv-hook-names-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let lld = dir.join("lld");
        std::fs::write(&lld, "").unwrap();
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&lld, std::fs::Permissions::from_mode(0o755)).unwrap();
        std::os::unix::fs::symlink("lld", dir.join("ld64.lld")).unwrap();
        let found = tools_on(dir.as_os_str(), None);
        assert_eq!(
            found.get("ld"),
            Some(&std::fs::canonicalize(&dir).unwrap().join("ld64.lld"))
        );
        std::fs::remove_dir_all(&dir).ok();
    }

    /// A tool the shell does not carry is taken from the bin
    /// `rv bootstrap buildtools` wrote — the case that made every `rv build`
    /// need a hand-edited PATH.
    #[test]
    fn a_tool_missing_from_path_is_taken_from_the_bootstrapped_bin() {
        let dir = std::env::temp_dir().join(format!("rv-hook-bootstrap-{}", std::process::id()));
        let path_dir = dir.join("path");
        let bin = dir.join("buildtools/bin");
        std::fs::create_dir_all(&path_dir).unwrap();
        std::fs::create_dir_all(&bin).unwrap();
        use std::os::unix::fs::PermissionsExt;
        for tool in [&bin.join("unifdef"), &bin.join("byacc")] {
            std::fs::write(tool, "").unwrap();
            std::fs::set_permissions(tool, std::fs::Permissions::from_mode(0o755)).unwrap();
        }
        let found = tools_on(path_dir.as_os_str(), Some(&bin));
        assert_eq!(
            found.get("unifdef"),
            Some(&std::fs::canonicalize(&bin).unwrap().join("unifdef"))
        );
        assert_eq!(
            found.get("byacc"),
            Some(&std::fs::canonicalize(&bin).unwrap().join("byacc"))
        );
        std::fs::remove_dir_all(&dir).ok();
    }

    /// PATH first: a host tool explicitly put in front of the bootstrapped bin
    /// stays in front of it, so a pinned buildtools directory cannot silently
    /// override an operator's choice.
    #[test]
    fn a_tool_on_path_wins_over_the_bootstrapped_bin() {
        let dir = std::env::temp_dir().join(format!("rv-hook-precedence-{}", std::process::id()));
        let path_dir = dir.join("path");
        let bin = dir.join("buildtools/bin");
        std::fs::create_dir_all(&path_dir).unwrap();
        std::fs::create_dir_all(&bin).unwrap();
        use std::os::unix::fs::PermissionsExt;
        for tool in [&path_dir.join("byacc"), &bin.join("byacc")] {
            std::fs::write(tool, "").unwrap();
            std::fs::set_permissions(tool, std::fs::Permissions::from_mode(0o755)).unwrap();
        }
        let found = tools_on(path_dir.as_os_str(), Some(&bin));
        assert_eq!(
            found.get("byacc"),
            Some(&std::fs::canonicalize(&path_dir).unwrap().join("byacc"))
        );
        assert_eq!(
            found.get("unifdef"),
            None,
            "a tool in neither place is left out, not pointed at a file that cannot run"
        );
        std::fs::remove_dir_all(&dir).ok();
    }

    /// Ninja runs a rule's `command` through `/bin/sh -c`, and a hook step's
    /// command is exactly the plan's argv (`RULES`). Quoting is therefore
    /// load-bearing: an argument holding a space, `$`, a backtick, `;`, `*` or
    /// a quote must reach the process as one literal word. The test above
    /// compares text; this one runs the text the way ninja will.
    #[test]
    fn a_generate_argv_reaches_the_process_as_the_words_it_was() {
        let out = Path::new(OUT);
        let words = ["a b", "$HOME", "`id`", "x;y", "*", "'q'", ""];
        let mut argv = vec!["printf".to_string(), "%s\\n".to_string()];
        argv.extend(words.iter().map(|w| w.to_string()));
        let p: Plan = serde_json::from_value(serde_json::json!({
            "version": 1,
            "inputs": [],
            "generate": [{
                "outputs": [format!("{OUT}/gen.txt")],
                "inputs": [],
                "argv": argv
            }],
            "compile": [], "link": [], "install": []
        }))
        .unwrap();

        let text = edges("xnu", &p, &out.join("src"), out, "").unwrap();
        let command = text
            .lines()
            .find_map(|line| line.strip_prefix("  argv = "))
            .unwrap_or_else(|| panic!("no argv line in {text}"));

        // Two decoders stand between the plan and the process: ninja turns
        // `$$` into `$` before it runs the command, then `/bin/sh -c` parses
        // the single quotes. Both are exercised here.
        let command = command.replace("$$", "$");

        let run = std::process::Command::new("/bin/sh")
            .arg("-c")
            .arg(command)
            .output()
            .unwrap();
        assert!(run.status.success(), "sh: {run:?}");
        let got: Vec<String> = String::from_utf8(run.stdout)
            .unwrap()
            .split('\n')
            .map(str::to_string)
            .collect();
        let want: Vec<String> = words
            .iter()
            .map(|w| w.to_string())
            .chain([String::new()])
            .collect();
        assert_eq!(
            got, want,
            "argv through ninja and sh was not the plan's words"
        );
    }

    /// The request carries exactly the contract's fields, and a hook that
    /// writes the same plan twice is accepted.
    #[test]
    fn the_request_holds_the_contract_fields() {
        let dir = std::env::temp_dir().join(format!("rv-hook-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let hook = dir.join("hook");
        write_script(
            &hook,
            &format!(
                "#!/bin/sh\nd=$(dirname \"$2\")\nprintf '{{\"version\": {CONTRACT}, \"inputs\": [], \"generate\": [], \"compile\": [], \"link\": [], \"install\": []}}' >\"$d/plan.json\"\n"
            ),
        );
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
        // A second build keeps one earlier plan, not a history of them.
        run("xnu", &hook, &request).expect("a deterministic hook");
        let mut kept: Vec<String> = std::fs::read_dir(dir.join("out"))
            .unwrap()
            .map(|e| e.unwrap().file_name().to_string_lossy().into_owned())
            .collect();
        kept.sort();
        assert_eq!(kept, ["plan.json", "plan.prev.json", "request.json"]);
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
