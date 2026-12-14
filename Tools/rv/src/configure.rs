// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! XNU's `config`: plan one invocation per component and run them natively.
//!
//! `config` turns `<xnu>/<component>/conf/{files,files.<arch>,Makefile.template}`
//! plus `<xnu>/config/MASTER.<machine>` into a `Makefile`, `ioconf.c` and one
//! `config_*.h` per optional device. The planner here reproduces exactly the
//! invocation the tree's build uses:
//!
//! ```text
//! <config> -c <xnu>/<component>/conf -d <xnu> -b config/<component> \
//!          -o <out> <xnu>/config/MASTER.<machine>
//! ```
//!
//! Flag order follows `Kernel/xnu/SETUP/config/main.c` itself: the option loop
//! at `main.c:76` consumes `-b` (`main.c:82`), `-d` (`main.c:86`), `-o`
//! (`main.c:90`) and `-c` (`main.c:94`), each taking one argument
//! (`main.c:98-102`); the remaining single positional is the machine
//! description, read as `argv[1]` at `main.c:119-126`. The output path is
//! `object_directory/build_directory/file` (`main.c:217-227`), so `-o <out>`
//! plus `-b config/<component>` writes into `<out>/config/<component>/`.
//! `Makefile` comes from `mkmakefile.c:191`, `ioconf.c` from `mkioconf.c:69`,
//! and `mkheaders.c:119-214` writes `<dev>.h` plus `meta_features.h`
//! (`mkheaders.c:142`); in this tree the headers carry the `config_` prefix
//! because that is how `conf/files` names the optional devices.
//!
//! The components are the directories with a `conf/files` — the same set as
//! `COMPONENTS` in `Tools/xnuhook/src/compile.rs:44`. A caller that already
//! holds the list passes it to [`plan`]; [`components`] derives it from the
//! tree and is therefore part of the I/O wrapper, not the planner.
//!
//! Nothing goes through a shell: [`execute`] builds `std::process::Command`
//! with an argv, as `xcrun.rs` does.

use std::fs;
use std::path::{Component as PathComponent, Path, PathBuf};
use std::process::Command;

/// The directory under the output root that `config` writes into: `<out>/config/<component>`.
/// XNU's `Tools/xnuhook/src/compile.rs:312` reads the generated files back from
/// the same place.
pub const BUILD_DIR: &str = "config";

/// Host default. The machine description is `<xnu>/config/MASTER.<machine>`.
pub const DEFAULT_MACHINE: &str = "x86_64";

/// One output the planner expects `config` to have written.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Output {
    /// A file the generators write on every successful run.
    File(PathBuf),
    /// `<dev>.h` for every optional device the parsed machine selects.
    /// The set depends on the `conf/files` conditions, so the plan names the
    /// directory and the `config_*.h` shape rather than a closed list.
    Headers { dir: PathBuf, pattern: &'static str },
}

/// One `config` invocation: the program, its argv (without the program),
/// where it runs, what must exist first, and what it must leave behind.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Step {
    pub program: PathBuf,
    pub argv: Vec<String>,
    pub cwd: PathBuf,
    pub dirs: Vec<PathBuf>,
    pub outputs: Vec<Output>,
}

/// The ordered invocations. One step per requested component, in the order given.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Plan {
    pub steps: Vec<Step>,
}

/// A component name is one ordinary path segment; anything else would let
/// `-c`/`-b` escape the source or output root.
fn segment(kind: &str, value: &str) -> Result<(), String> {
    let mut parts = Path::new(value).components();
    match (parts.next(), parts.next()) {
        (Some(PathComponent::Normal(_)), None) => Ok(()),
        _ => Err(format!(
            "error: E-CONFIG: {kind} '{value}' is not a single path segment"
        )),
    }
}

fn text(path: &Path) -> Result<String, String> {
    path.to_str()
        .map(String::from)
        .ok_or_else(|| format!("error: E-CONFIG: path {} is not UTF-8", path.display()))
}

/// Build the ordered `config` invocations. Pure: no filesystem access, no
/// environment, no process. Callers must already have absolute paths.
pub fn plan(
    config: &Path,
    xnu: &Path,
    components: &[String],
    machine: &str,
    output_root: &Path,
) -> Result<Plan, String> {
    if components.is_empty() {
        return Err(String::from("error: E-CONFIG: no components to configure"));
    }
    segment("machine", machine)?;

    let master = xnu.join("config").join(format!("MASTER.{machine}"));
    let mut steps = Vec::with_capacity(components.len());
    for component in components {
        segment("component", component)?;
        let conf = xnu.join(component).join("conf");
        let build = Path::new(BUILD_DIR).join(component);
        let dir = output_root.join(BUILD_DIR).join(component);
        let argv = vec![
            String::from("-c"),
            text(&conf)?,
            String::from("-d"),
            text(xnu)?,
            String::from("-b"),
            text(&build)?,
            String::from("-o"),
            text(output_root)?,
            text(&master)?,
        ];
        let outputs = vec![
            Output::File(dir.join("Makefile")),
            Output::File(dir.join("ioconf.c")),
            Output::File(dir.join("meta_features.h")),
            Output::Headers {
                dir: dir.clone(),
                pattern: "config_*.h",
            },
        ];
        steps.push(Step {
            program: config.to_path_buf(),
            argv,
            cwd: output_root.to_path_buf(),
            dirs: vec![dir],
            outputs,
        });
    }
    Ok(Plan { steps })
}

/// The components present in the tree, sorted: every top-level directory of
/// `xnu` holding a `conf/files`. This is the same set as `COMPONENTS`
/// (`Tools/xnuhook/src/compile.rs:44`); sorting keeps the plan deterministic.
pub fn components(xnu: &Path) -> Result<Vec<String>, String> {
    let entries =
        fs::read_dir(xnu).map_err(|e| format!("error: E-CONFIG: read {}: {e}", xnu.display()))?;
    let mut names = Vec::new();
    for entry in entries {
        let entry = entry.map_err(|e| format!("error: E-CONFIG: read {}: {e}", xnu.display()))?;
        if !entry
            .file_type()
            .map_err(|e| format!("error: E-CONFIG: stat {}: {e}", entry.path().display()))?
            .is_dir()
        {
            continue;
        }
        if entry.path().join("conf").join("files").is_file() {
            let name = entry
                .file_name()
                .into_string()
                .map_err(|name| format!("error: E-CONFIG: component {name:?} is not UTF-8"))?;
            names.push(name);
        }
    }
    names.sort();
    if names.is_empty() {
        return Err(format!(
            "error: E-CONFIG: {} has no <component>/conf/files",
            xnu.display()
        ));
    }
    Ok(names)
}

/// What a dry run prints, one line per action: the `mkdir`, then the command
/// with its working directory. Quoting is for reading, not for re-running.
impl Plan {
    pub fn lines(&self) -> Vec<String> {
        let mut lines = Vec::new();
        for step in &self.steps {
            for dir in &step.dirs {
                lines.push(format!("mkdir -p {}", dir.display()));
            }
            let mut line = format!("(cd {} && {}", step.cwd.display(), step.program.display());
            for arg in &step.argv {
                line.push(' ');
                line.push_str(arg);
            }
            line.push(')');
            lines.push(line);
        }
        lines
    }
}

/// Print [`Plan::lines`] without touching the filesystem or running anything.
pub fn dry_run(plan: &Plan) {
    for line in plan.lines() {
        println!("{line}");
    }
}

/// Does `dir` hold at least one file matching a `prefix*suffix` pattern? That
/// is the only shape [`Output::Headers`] emits, so the declared pattern is
/// actually checked rather than merely carried.
fn any_matching(dir: &Path, pattern: &str) -> bool {
    let (prefix, suffix) = pattern.split_once('*').unwrap_or((pattern, ""));
    let Ok(entries) = fs::read_dir(dir) else {
        return false;
    };
    entries.flatten().any(|entry| {
        entry.file_name().to_str().is_some_and(|name| {
            name.len() >= prefix.len() + suffix.len()
                && name.starts_with(prefix)
                && name.ends_with(suffix)
        })
    })
}

fn status_text(status: &std::process::ExitStatus) -> String {
    match status.code() {
        Some(code) => format!("exit status {code}"),
        None => String::from("a signal"),
    }
}

/// Create each step's directories, run it, and stop at the first failure with
/// the tool's stderr. After a run, every `Output::File` must exist and the
/// header directory must hold at least one file matching its declared pattern;
/// an empty directory means the step reported success but generated nothing.
pub fn execute(plan: &Plan) -> Result<(), String> {
    for step in &plan.steps {
        for dir in &step.dirs {
            fs::create_dir_all(dir)
                .map_err(|e| format!("error: E-CONFIG: mkdir -p {}: {e}", dir.display()))?;
        }
        let run = Command::new(&step.program)
            .args(&step.argv)
            .current_dir(&step.cwd)
            .output()
            .map_err(|e| format!("error: E-CONFIG: run {}: {e}", step.program.display()))?;
        if !run.stdout.is_empty() {
            print!("{}", String::from_utf8_lossy(&run.stdout));
        }
        if !run.status.success() {
            let stderr = String::from_utf8_lossy(&run.stderr);
            return Err(format!(
                "error: E-CONFIG: {} {} failed with {}: {}",
                step.program.display(),
                step.argv.join(" "),
                status_text(&run.status),
                stderr.trim()
            ));
        }
        for output in &step.outputs {
            match output {
                Output::File(path) if !path.is_file() => {
                    return Err(format!(
                        "error: E-CONFIG-OUTPUT: {} wrote no {}",
                        step.program.display(),
                        path.display()
                    ));
                }
                Output::Headers { dir, pattern } if !dir.is_dir() => {
                    return Err(format!(
                        "error: E-CONFIG-OUTPUT: {} wrote no header directory {}",
                        step.program.display(),
                        dir.display()
                    ));
                }
                Output::Headers { dir, pattern } if !any_matching(dir, pattern) => {
                    return Err(format!(
                        "error: E-CONFIG-OUTPUT: {} wrote no {pattern} in {}",
                        step.program.display(),
                        dir.display()
                    ));
                }
                _ => {}
            }
        }
    }
    Ok(())
}

/// Find the host `config` binary: `RV_CONFIG` wins, then the two paths the
/// stage-1 build uses. Unlike the tests, the command does not build it; the
/// error says how.
fn config_binary(tree: &Path) -> Result<PathBuf, String> {
    if let Some(value) = std::env::var_os("RV_CONFIG") {
        let path = PathBuf::from(value);
        if !path.is_file() {
            return Err(format!(
                "error: E-CONFIG: RV_CONFIG={} is not a file",
                path.display()
            ));
        }
        return Ok(path);
    }
    for candidate in [
        tree.join("build/host/bin/config"),
        tree.join("build/host/config/config"),
    ] {
        if candidate.is_file() {
            return Ok(candidate);
        }
    }
    Err(String::from(
        "error: E-CONFIG: no config binary; set RV_CONFIG or build one with\n  \
         bash Tools/toolchain/buildtools/config/build.sh Kernel/xnu/SETUP/config <out>/config <obj>",
    ))
}

/// `rv configure [--dry-run] [-m <machine>] [-o <out>] [-c <config>] [<component>...]`
///
/// With no components the list comes from the tree ([`components`]). `-o`
/// defaults to `<tree>/build`, the output root `Tools/xnuhook/src/compile.rs`
/// expects. `-c`/`RV_CONFIG` selects the host binary ([`config_binary`]).
pub fn run(tree: &Path, args: &[String]) -> Result<(), String> {
    let mut dry = false;
    let mut machine = String::from(DEFAULT_MACHINE);
    let mut output: Option<PathBuf> = None;
    let mut config: Option<PathBuf> = None;
    let mut wanted: Vec<String> = Vec::new();

    let mut rest = args.iter();
    while let Some(arg) = rest.next() {
        match arg.as_str() {
            "--dry-run" => dry = true,
            "-m" => {
                machine = rest
                    .next()
                    .cloned()
                    .ok_or_else(|| String::from("error: E-CONFIG: -m needs a machine name"))?;
            }
            "-o" => {
                output = Some(PathBuf::from(rest.next().ok_or_else(|| {
                    String::from("error: E-CONFIG: -o needs an output root")
                })?));
            }
            "-c" => {
                config = Some(PathBuf::from(rest.next().ok_or_else(|| {
                    String::from("error: E-CONFIG: -c needs a config binary")
                })?));
            }
            other if other.starts_with('-') => {
                return Err(format!(
                    "error: E-CONFIG: unknown option '{other}' (usage: rv configure \
                     [--dry-run] [-m <machine>] [-o <out>] [-c <config>] [<component>...])"
                ));
            }
            other => wanted.push(other.to_string()),
        }
    }

    let tree = std::path::absolute(tree)
        .map_err(|e| format!("error: E-CONFIG: {}: {e}", tree.display()))?;
    let xnu = tree.join("Kernel").join("xnu");
    let output = output.unwrap_or_else(|| tree.join("build"));
    let output = std::path::absolute(&output)
        .map_err(|e| format!("error: E-CONFIG: {}: {e}", output.display()))?;
    let config = match config {
        Some(path) => path,
        None => config_binary(&tree)?,
    };
    // The steps run with `<out>` as cwd, so a relative binary or RV_CONFIG
    // would stop resolving after the chdir.
    let config = std::path::absolute(&config)
        .map_err(|e| format!("error: E-CONFIG: {}: {e}", config.display()))?;
    let components = if wanted.is_empty() {
        components(&xnu)?
    } else {
        wanted
    };

    let plan = plan(&config, &xnu, &components, &machine, &output)?;
    if dry {
        dry_run(&plan);
        Ok(())
    } else {
        execute(&plan)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::{SystemTime, UNIX_EPOCH};

    fn repo() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("..")
            .join("..")
            .canonicalize()
            .unwrap()
    }

    /// A new directory per run: `mkdir -p .scratch/config-rv/<name>-<pid>-<nanos>`
    /// never reuses (or deletes) an earlier one.
    fn scratch(name: &str) -> PathBuf {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = repo()
            .join(".scratch")
            .join("config-rv")
            .join(format!("{name}-{}-{nanos}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    fn component(name: &str) -> String {
        String::from(name)
    }

    #[test]
    fn one_step_per_component_in_order() {
        let xnu = Path::new("/src/xnu");
        let out = Path::new("/out");
        let plan = plan(
            Path::new("/bin/config"),
            xnu,
            &[component("osfmk"), component("bsd")],
            "x86_64",
            out,
        )
        .unwrap();
        assert_eq!(plan.steps.len(), 2, "one invocation per component");
        assert_eq!(
            plan.steps[0].argv[1], "/src/xnu/osfmk/conf",
            "the first step is the first requested component"
        );
        assert_eq!(
            plan.steps[1].argv[1], "/src/xnu/bsd/conf",
            "the second step is the second requested component"
        );
    }

    /// The documented order: `-c <conf> -d <xnu> -b config/<component> -o <out> <MASTER>`.
    #[test]
    fn argv_is_the_documented_flag_order() {
        let plan = plan(
            Path::new("/bin/config"),
            Path::new("/src/xnu"),
            &[component("osfmk")],
            "x86_64",
            Path::new("/out"),
        )
        .unwrap();
        let step = &plan.steps[0];
        assert_eq!(step.program, PathBuf::from("/bin/config"));
        assert_eq!(
            step.argv,
            vec![
                "-c",
                "/src/xnu/osfmk/conf",
                "-d",
                "/src/xnu",
                "-b",
                "config/osfmk",
                "-o",
                "/out",
                "/src/xnu/config/MASTER.x86_64",
            ],
            "main.c:76-110 takes -c/-d/-b/-o then one MASTER positional"
        );
        assert_eq!(step.cwd, PathBuf::from("/out"));
        assert_eq!(step.dirs, vec![PathBuf::from("/out/config/osfmk")]);
    }

    /// `mkmakefile.c:191`, `mkioconf.c:69` and `mkheaders.c:142` write these
    /// three files; `mkheaders.c:214` writes `<dev>.h` beside them.
    #[test]
    fn outputs_are_what_config_writes() {
        let plan = plan(
            Path::new("/bin/config"),
            Path::new("/src/xnu"),
            &[component("osfmk")],
            "arm64",
            Path::new("/out"),
        )
        .unwrap();
        let outputs = &plan.steps[0].outputs;
        assert!(outputs.contains(&Output::File(PathBuf::from("/out/config/osfmk/Makefile"))));
        assert!(outputs.contains(&Output::File(PathBuf::from("/out/config/osfmk/ioconf.c"))));
        assert!(outputs.contains(&Output::File(PathBuf::from(
            "/out/config/osfmk/meta_features.h"
        ))));
        assert!(outputs.contains(&Output::Headers {
            dir: PathBuf::from("/out/config/osfmk"),
            pattern: "config_*.h",
        }));
    }

    #[test]
    fn rejects_components_that_escape_the_tree() {
        for bad in ["", ".", "..", "../bsd", "/bsd"] {
            let err = plan(
                Path::new("/bin/config"),
                Path::new("/src/xnu"),
                &[component(bad)],
                "x86_64",
                Path::new("/out"),
            )
            .unwrap_err();
            assert!(err.contains("not a single path segment"), "{bad:?}: {err}");
        }
    }

    /// A non-zero step ends the run with its status, before later components.
    #[test]
    fn stops_on_the_first_failed_step() {
        let out = scratch("fail").join("out");
        let plan = plan(
            Path::new("false"),
            Path::new("/src/xnu"),
            &[component("osfmk"), component("bsd")],
            "x86_64",
            &out,
        )
        .unwrap();
        let err = execute(&plan).unwrap_err();
        assert!(err.contains("failed with exit status 1"), "{err}");
        assert!(
            !out.join("config").join("bsd").exists(),
            "the second component must not start"
        );
    }

    /// A step that exits 0 but leaves the header directory empty must fail.
    /// The directory existing is not the claim; the declared pattern is.
    #[test]
    fn an_empty_header_directory_is_not_a_success() {
        let dir = scratch("headers").join("out");
        fs::create_dir_all(&dir).unwrap();
        let step = Step {
            program: PathBuf::from("/usr/bin/true"),
            argv: Vec::new(),
            cwd: dir.clone(),
            dirs: Vec::new(),
            outputs: vec![Output::Headers {
                dir: dir.clone(),
                pattern: "config_*.h",
            }],
        };
        let err = execute(&Plan {
            steps: vec![step.clone()],
        })
        .unwrap_err();
        assert!(err.contains("wrote no config_*.h"), "{err}");

        fs::write(dir.join("config_alpha.h"), "").unwrap();
        execute(&Plan { steps: vec![step] }).unwrap();
    }

    #[test]
    fn dry_run_names_directories_and_the_command() {
        let plan = plan(
            Path::new("/bin/config"),
            Path::new("/src/xnu"),
            &[component("osfmk")],
            "x86_64",
            Path::new("/out"),
        )
        .unwrap();
        let lines = plan.lines();
        assert_eq!(lines[0], "mkdir -p /out/config/osfmk");
        assert!(lines[1].contains("/bin/config -c /src/xnu/osfmk/conf"));
        assert!(lines[1].ends_with("/src/xnu/config/MASTER.x86_64)"));
    }

    /// End to end against the real tree: build or locate `config`, plan one
    /// component (`osfmk`), execute, and check the generated files.
    ///
    /// `RV_CONFIG` selects an existing binary. Without it the test builds one
    /// with `bash Tools/toolchain/buildtools/config/build.sh
    /// Kernel/xnu/SETUP/config <run>/bin/config <run>/obj`; if that toolchain
    /// is unavailable the test prints a SKIP line and returns instead of
    /// failing the suite.
    #[test]
    fn osfmk_configures_end_to_end() {
        let xnu = repo().join("Kernel/xnu");
        let run = scratch("e2e");
        let config = match std::env::var_os("RV_CONFIG") {
            Some(value) => PathBuf::from(value),
            None => {
                let bin = run.join("bin/config");
                let obj = run.join("obj");
                let script = repo().join("Tools/toolchain/buildtools/config/build.sh");
                let built = Command::new("bash")
                    .arg(&script)
                    .arg(xnu.join("SETUP/config"))
                    .arg(&bin)
                    .arg(&obj)
                    .output();
                match built {
                    Ok(out) if out.status.success() => bin,
                    Ok(out) => {
                        eprintln!(
                            "SKIP osfmk_configures_end_to_end: building config exited {}: {}",
                            out.status,
                            String::from_utf8_lossy(&out.stderr).trim()
                        );
                        return;
                    }
                    Err(err) => {
                        eprintln!(
                            "SKIP osfmk_configures_end_to_end: cannot run the config build: {err}"
                        );
                        return;
                    }
                }
            }
        };

        let out = run.join("out");
        let plan = plan(&config, &xnu, &[component("osfmk")], "x86_64", &out).unwrap();
        execute(&plan).unwrap();

        let dir = out.join("config").join("osfmk");
        assert!(dir.join("Makefile").is_file(), "no generated Makefile");
        assert!(dir.join("ioconf.c").is_file(), "no generated ioconf.c");
        let headers: Vec<String> = fs::read_dir(&dir)
            .unwrap()
            .filter_map(|entry| entry.ok())
            .filter_map(|entry| entry.file_name().into_string().ok())
            .filter(|name| name.starts_with("config_") && name.ends_with(".h"))
            .collect();
        assert!(
            !headers.is_empty(),
            "config wrote no config_*.h in {}",
            dir.display()
        );
    }
}
