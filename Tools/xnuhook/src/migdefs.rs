// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! mig over the kernel's `.defs` interfaces (WP1.5). For `osfmk/mach` mig
//! writes `mach/<stem>.h`, `<stem>_user.c` and `<stem>_server.c` — the names
//! `osfmk/mach/Makefile:350` builds — the headers and servers every osfmk
//! source includes and links; without them the compile stops at
//! `<mach/task.h>`.
//!
//! The other osfmk directories name their output in their own rules
//! (`device_server.h` from `device.defs`, `UNDReplyServer.h` from
//! `UNDReply.defs`), so those edges are read from the rule's flags rather
//! than assembled from the stem.
//!
//! The list is the one `osfmk/mach/Makefile` builds the kernel from,
//! `MIG_KUHDRS`/`MIG_KUSRC` and `MIG_KSHDRS`/`MIG_KSSRC`, read from the
//! file rather than restated here. One mig run writes all three outputs: the
//! kernel compiles the server side and the tree keeps the user side for the
//! header. The invocation is the one rv's own `mig` rule uses
//! (`Tools/rv/src/ninja.rs:79`) with the kernel's flags
//! (`makedefs/MakeInc.def:1240`): `-I` must be attached to its directory,
//! because the driver script's option loop treats a detached `-I` as a
//! definition and then reads the directory as a `.defs` input.
//!
//! Nothing is planned when the request names no `mig`: rv leaves a tool out
//! rather than hand the plan a path that does not run.

use super::Generate;
use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};

/// The kernel flags mig needs: the kernel's own definitions
/// (`MakeInc.def:157`, without the machine-config values that need the
/// configure step), the kernel side of the interface and the `mach_msg2`
/// entry points (`MakeInc.def:1246-1259`). `KERNEL_PRIVATE` is what opens
/// the interfaces inside a `#ifdef KERNEL_PRIVATE` — without it `upl.defs`
/// stops at "type `upl_t` not defined".
const MIG_FLAGS: &[&str] = &[
    "-DAPPLE",
    "-DKERNEL",
    "-DKERNEL_PRIVATE",
    "-DXNU_KERNEL_PRIVATE",
    "-DPRIVATE",
    "-DMACH_KERNEL_PRIVATE",
    "-DKERNEL_SERVER=1",
    "-mach_msg2",
    "-novouchers",
];

/// The kernel-user half of `MakeInc.def:1256-1262`: the same interface built as
/// the caller sees it, with the routine names unsuffixed. It replaces
/// `-DKERNEL_SERVER=1` rather than adding to it.
const MIG_KUFLAGS: &[&str] = &[
    "-DKERNEL_USER=1",
    "-DEXC_SERVER_AUDITTOKEN=1",
    "-DMACH_EXC_SERVER_AUDITTOKEN=1",
    "-maxonstack",
    "1024",
];

pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    hook: &Path,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Generate>, String> {
    let Some(mig) = tools.get("mig") else {
        return Ok(Vec::new());
    };
    let makefile = src.join("osfmk/mach/Makefile");
    let text = std::fs::read_to_string(&makefile)
        .map_err(|e| format!("E-HOOK-MIG: cannot read {}: {e}", makefile.display()))?;
    let arch = target
        .split('-')
        .next()
        .ok_or("E-HOOK-MIG: the target names no architecture")?;
    let include = format!("-I{}", src.join("osfmk").display());
    let mut base: Vec<String> = vec![mig.display().to_string(), "-arch".into(), arch.into()];
    base.push(include);
    // `<System/mach/…>` is the SDK's name for a header this tree keeps in
    // `osfmk/mach`; the aliases below land under `<out>`, so mig and the
    // compile both find them from there.
    base.push(format!("-I{}", out.display()));
    base.extend(MIG_FLAGS.iter().map(|flag| (*flag).to_string()));
    let mut edges = interfaces(src, out, &base, &text, "mach")?;
    // The other osfmk directories write MIG output too, and none of them uses
    // `mach`'s names: `device_server.h` carries no `device.defs` stem,
    // `UNDReplyServer.h` has no `_server` infix. Each one states its outputs
    // in its own rule, so they are read from the rule rather than guessed.
    for dir in ["device", "kextd", "gssd", "lockd", "UserNotification"] {
        let makefile = src.join("osfmk").join(dir).join("Makefile");
        if let Ok(text) = std::fs::read_to_string(&makefile) {
            edges.extend(rule_edges(src, out, &base, &text, dir)?);
        }
    }
    // `resource_notify.defs:36-37` imports `<System/mach/resource_monitors.h>`
    // and `<System/mach/clock_types.h>`: the SDK's `System` framework name for
    // headers this tree keeps in `osfmk/mach`. The generated header carries
    // that import into every source that includes it, so the alias has to
    // exist under the name it uses.
    let mut aliases: BTreeSet<String> = BTreeSet::new();
    for stem in stems(&text) {
        let defs = src.join("osfmk/mach").join(format!("{stem}.defs"));
        let Ok(body) = std::fs::read_to_string(&defs) else {
            continue;
        };
        for word in body.split('<').filter_map(|part| part.split('>').next()) {
            if let Some(name) = word.strip_prefix("System/mach/") {
                aliases.insert(name.to_string());
            }
        }
    }
    for name in aliases {
        let from = src.join("osfmk/mach").join(&name);
        if !from.is_file() {
            continue;
        }
        let to = out.join("System/mach").join(&name);
        edges.push(Generate {
            argv: vec![
                hook.display().to_string(),
                "--export".into(),
                from.display().to_string(),
                to.display().to_string(),
            ],
            inputs: vec![from],
            outputs: vec![to],
        });
    }
    Ok(edges)
}

/// The mig edges for one directory of `.defs` files: the stems come from that
/// directory's own Makefile lists, and each stem gets one run that writes the
/// header and both sources plus a second that writes the server header.
fn interfaces(
    src: &Path,
    out: &Path,
    base: &[String],
    text: &str,
    dir: &str,
) -> Result<Vec<Generate>, String> {
    let defs_dir = src.join("osfmk").join(dir);
    let out_dir = out.join(dir);
    let mut edges = Vec::new();
    for stem in stems(text) {
        let defs = defs_dir.join(format!("{stem}.defs"));
        if !defs.is_file() {
            continue;
        }
        let header = out_dir.join(format!("{stem}.h"));
        // `notify.defs` is a MIG interface whose *numbers* live only in
        // comments (`/* MACH_NOTIFY_PORT_DESTROYED: 0105 */`), so mig cannot
        // write the header `ipc_policy.c` needs: the constants are in the
        // hand-written `osfmk/mach/notify.h`, and a generated `mach/notify.h`
        // in the out directory shadows it. The server source is still generated.
        let client_header = if stem == "notify" {
            String::from("/dev/null")
        } else {
            header.display().to_string()
        };
        let user = out_dir.join(format!("{stem}_user.c"));
        let server = out_dir.join(format!("{stem}_server.c"));
        let server_header = out_dir.join(format!("{stem}_server.h"));
        let mut base = base.to_vec();
        base.push(format!("-I{}", defs_dir.display()));
        // `osfmk/mach/Makefile:442-460` runs mig twice per interface: the
        // kernel-user run writes the client header and `_user.c`, the kernel
        // server run writes `_server.c` and `_server.h`. One run cannot write
        // both, because `-DKERNEL_SERVER=1` renames the routines it declares:
        // `mach_vm_remap` becomes `mach_vm_remap_external`, and a source that
        // calls the client name (`kern_stackshot.c`) has no declaration left.
        let mut client = base
            .iter()
            .filter(|flag| flag.as_str() != "-DKERNEL_SERVER=1")
            .cloned()
            .collect::<Vec<_>>();
        client.extend(MIG_KUFLAGS.iter().map(|flag| (*flag).to_string()));
        client.extend([
            "-user".to_string(),
            user.display().to_string(),
            "-header".to_string(),
            client_header,
            "-server".to_string(),
            String::from("/dev/null"),
            "-sheader".to_string(),
            String::from("/dev/null"),
            defs.display().to_string(),
        ]);
        edges.push(Generate {
            argv: client,
            inputs: vec![defs.clone()],
            outputs: if stem == "notify" {
                vec![user]
            } else {
                vec![header, user]
            },
        });
        // The server run names its source with `-server` and its header with
        // `-sheader`; the kernel compiles the source and includes the header as
        // `<mach/<stem>_server.h>`.
        let mut argv = base;
        argv.extend([
            "-user".to_string(),
            String::from("/dev/null"),
            "-header".to_string(),
            String::from("/dev/null"),
            "-server".to_string(),
            server.display().to_string(),
            "-sheader".to_string(),
            server_header.display().to_string(),
            defs.display().to_string(),
        ]);
        edges.push(Generate {
            argv,
            inputs: vec![defs],
            outputs: vec![server, server_header],
        });
    }
    Ok(edges)
}

/// One makefile rule: its target list, the pattern target when it is a
/// pattern rule, the prerequisite, and the recipe lines under it.
struct Rule {
    targets: String,
    pattern: Option<String>,
    prereq: Option<String>,
    recipe: Vec<String>,
}

fn rules(text: &str) -> Vec<Rule> {
    let joined = text.replace("\\\n", " ");
    let mut out: Vec<Rule> = Vec::new();
    for line in joined.lines() {
        if line.starts_with('\t') {
            if let Some(rule) = out.last_mut() {
                rule.recipe.push(line.trim().to_string());
            }
            continue;
        }
        if line.trim().is_empty() {
            continue;
        }
        if let Some((head, _)) = line.split_once('=') {
            if !head.contains(':') {
                continue;
            }
        }
        let Some((head, rest)) = line.split_once(':') else {
            continue;
        };
        let parts: Vec<&str> = rest.split(':').collect();
        let (pattern, prereq) = if parts.len() >= 2 {
            (
                Some(parts[0].trim().to_string()),
                Some(parts[1].trim().to_string()),
            )
        } else {
            (None, Some(parts[0].trim().to_string()))
        };
        out.push(Rule {
            targets: head.trim().to_string(),
            pattern,
            prereq,
            recipe: Vec::new(),
        });
    }
    out
}

fn variables(text: &str) -> BTreeMap<String, String> {
    let joined = text.replace("\\\n", " ");
    let mut vars = BTreeMap::new();
    for line in joined.lines() {
        if line.starts_with('\t') {
            continue;
        }
        let Some((name, value)) = line.split_once('=') else {
            continue;
        };
        let name = name.trim();
        if name.is_empty() || name.contains(char::is_whitespace) || name.contains(':') {
            continue;
        }
        vars.insert(name.to_string(), value.trim().to_string());
    }
    vars
}

/// Expand the makefile variables named in `text`, bounded so a self-naming
/// variable cannot spin.
fn expand(text: &str, vars: &BTreeMap<String, String>) -> Vec<String> {
    let mut value = text.to_string();
    for _ in 0..8 {
        let mut changed = false;
        for (name, replacement) in vars {
            for form in [format!("${{{name}}}"), format!("$({name})")] {
                if value.contains(&form) {
                    value = value.replace(&form, replacement);
                    changed = true;
                }
            }
        }
        if !changed {
            break;
        }
    }
    value.split_whitespace().map(String::from).collect()
}

/// The `-header`/`-user`/`-server`/`-sheader` arguments of a MIG rule, as the
/// flag and the name it writes. `/dev/null` is mig's "write nothing here".
fn mig_outputs(recipe: &[String]) -> Vec<(String, String)> {
    let mut out = Vec::new();
    for line in recipe {
        if !line.contains("MIG") {
            continue;
        }
        let words: Vec<&str> = line.split_whitespace().collect();
        for (i, word) in words.iter().enumerate() {
            if !matches!(*word, "-header" | "-user" | "-server" | "-sheader") {
                continue;
            }
            let Some(name) = words.get(i + 1) else {
                continue;
            };
            if *name == "/dev/null" {
                continue;
            }
            out.push(((*word).to_string(), (*name).to_string()));
        }
    }
    out
}

fn match_pattern(pattern: &str, target: &str) -> Option<String> {
    let (pre, post) = pattern.split_once('%')?;
    let stem = target.strip_prefix(pre)?.strip_suffix(post)?;
    (!stem.is_empty()).then(|| stem.to_string())
}

/// The mig edges for a directory whose makefile states its own output names:
/// `device` writes `device_server.h` from `device.defs`, and
/// `UserNotification` writes `UNDReplyServer.h` from `UNDReply.defs`, so a
/// name assembled from the stem alone would miss both.
fn rule_edges(
    src: &Path,
    out: &Path,
    base: &[String],
    text: &str,
    dir: &str,
) -> Result<Vec<Generate>, String> {
    let defs_dir = src.join("osfmk").join(dir);
    let out_dir = out.join(dir);
    let vars = variables(text);
    let mut edges = Vec::new();
    for rule in rules(text) {
        let outputs = mig_outputs(&rule.recipe);
        if outputs.is_empty() {
            continue;
        }
        let pattern = rule.pattern.as_deref().unwrap_or("");
        let mut stems: BTreeSet<String> = BTreeSet::new();
        if pattern.contains('%') {
            for target in expand(&rule.targets, &vars) {
                if let Some(stem) = match_pattern(pattern, &target) {
                    stems.insert(stem);
                }
            }
        } else if let Some(first) = expand(rule.prereq.as_deref().unwrap_or(""), &vars).first() {
            if let Some(stem) = first.strip_suffix(".defs") {
                stems.insert(stem.to_string());
            }
        }
        for stem in stems {
            let defs = defs_dir.join(format!("{stem}.defs"));
            if !defs.is_file() {
                continue;
            }
            let mut base = base.to_vec();
            base.push(format!("-I{}", defs_dir.display()));
            let mut argv = base.clone();
            let mut written = Vec::new();
            for (flag, name) in &outputs {
                let path = out_dir.join(name.replace("$*", &stem));
                argv.push(flag.clone());
                argv.push(path.display().to_string());
                written.push(path);
            }
            argv.push(defs.display().to_string());
            edges.push(Generate {
                argv,
                inputs: vec![defs],
                outputs: written,
            });
        }
    }
    Ok(edges)
}

/// The `.defs` stems `osfmk/mach/Makefile` builds sources and headers from:
/// `task_server.c`, `task_user.c`, `task_server.h` and `task.h` all name
/// `task`.
///
/// Both sides count. The kernel lists (`MIG_KUHDRS`, `MIG_KUSRC`,
/// `MIG_KSHDRS`, `MIG_KSSRC`) name the interfaces the kernel compiles, and
/// the user lists (`MIG_UUHDRS`, `MIG_USHDRS`) name the headers the rest of
/// the kernel includes without a server — `mach/mach_interface.h` includes
/// `<mach/clock_priv.h>`, which only `MIG_UUHDRS` names, so a plan from the
/// kernel lists alone leaves that header unwritten.
fn stems(text: &str) -> BTreeSet<String> {
    let mut names = BTreeSet::new();
    let mut list = String::new();
    let joined = text.replace("\\\n", " ");
    for line in joined.lines() {
        let (name, value) = match line.split_once('=') {
            Some((name, value)) => (name.trim(), value),
            None => continue,
        };
        if !matches!(
            name,
            "MIG_KUHDRS" | "MIG_KUSRC" | "MIG_KSHDRS" | "MIG_KSSRC" | "MIG_UUHDRS" | "MIG_USHDRS"
        ) {
            continue;
        }
        list.push_str(value);
        list.push(' ');
    }
    for word in list.split_whitespace() {
        let stem = word
            .strip_suffix("_server.c")
            .or_else(|| word.strip_suffix("_user.c"))
            .or_else(|| word.strip_suffix("_server.h"))
            .or_else(|| word.strip_suffix(".h"));
        if let Some(stem) = stem {
            names.insert(stem.to_string());
        }
    }
    names
}

#[cfg(test)]
mod tests {
    use super::*;

    fn kernel() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .and_then(Path::parent)
            .unwrap()
            .join("Kernel/xnu")
    }

    /// The bootstrapped stage-1 bin, if one has been built: `rv bootstrap
    /// buildtools` writes `build/toolchain/<hash>/bin`, and that is where the
    /// pinned `mig` lives.
    fn bootstrapped_bin() -> Option<PathBuf> {
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
        let mut found: Vec<PathBuf> = std::fs::read_dir(root.join("build/toolchain"))
            .ok()?
            .flatten()
            .map(|entry| entry.path().join("bin"))
            .filter(|dir| dir.is_dir())
            .collect();
        found.sort();
        found.pop()
    }

    /// The first `name` found in `boot`, then in the `path` directories. Pure,
    /// and without a shell: `command -v` needs one, and so does anything it
    /// starts.
    fn resolve(name: &str, boot: Option<&Path>, path: Option<&std::ffi::OsStr>) -> Option<PathBuf> {
        let mut dirs: Vec<PathBuf> = Vec::new();
        if let Some(boot) = boot {
            dirs.push(boot.to_path_buf());
        }
        if let Some(path) = path {
            dirs.extend(std::env::split_paths(path));
        }
        dirs.into_iter()
            .map(|dir| dir.join(name))
            .find(|candidate| candidate.is_file())
    }

    fn mig() -> Option<PathBuf> {
        if let Some(path) = std::env::var_os("RV_MIG") {
            return Some(PathBuf::from(path));
        }
        let boot = bootstrapped_bin();
        let path = std::env::var_os("PATH");
        resolve("mig", boot.as_deref(), path.as_deref())
    }

    /// The headers the kernel includes without a server come from the
    /// user-side lists: `<mach/clock_priv.h>` (in `mach_interface.h`),
    /// `mach_voucher_attr_control.h` and `notify_server.h` are named only by
    /// `MIG_UUHDRS`/`MIG_USHDRS`, so a plan from the kernel lists alone
    /// never writes them.
    #[test]
    fn user_side_headers_are_planned_too() {
        let src = kernel();
        let text = std::fs::read_to_string(src.join("osfmk/mach/Makefile")).unwrap();
        let names = stems(&text);
        for stem in ["clock_priv", "notify", "mach_voucher_attr_control"] {
            assert!(names.contains(stem), "{stem}.h is never generated");
        }
    }

    /// The kernel's Makefile names the interface list; the plan covers each
    /// `.defs` the tree holds, and nothing else.
    /// `device.defs` writes `device_server.h` and `UNDReply.defs` writes
    /// `UNDReplyServer.h`: neither name is the stem the `.defs` file has, so
    /// both come from the rule's `-sheader`.
    #[test]
    fn a_rule_names_the_header_its_defs_writes() {
        let src = kernel();
        let out = Path::new("/out");
        let base: Vec<String> = vec!["/mig".to_string()];

        for (dir, defs, header) in [
            ("device", "device.defs", "device_server.h"),
            ("kextd", "kextd_mach.defs", "kextd_mach.h"),
            ("UserNotification", "UNDReply.defs", "UNDReplyServer.h"),
        ] {
            let text = std::fs::read_to_string(src.join("osfmk").join(dir).join("Makefile"))
                .expect("the makefile is in the tree");
            let edges = rule_edges(&src, out, &base, &text, dir).unwrap();
            let edge = edges
                .iter()
                .find(|e| e.outputs.iter().any(|o| o.ends_with(header)))
                .unwrap_or_else(|| panic!("{dir}: no edge writes {header}"));
            assert!(
                edge.inputs.iter().any(|i| i.ends_with(defs)),
                "{dir}: {header} is not read from {defs}: {:?}",
                edge.inputs
            );
            assert_eq!(edge.argv[0], "/mig");
        }
    }

    #[test]
    fn every_kernel_defs_the_makefile_lists_is_planned() {
        let src = kernel();
        let text = std::fs::read_to_string(src.join("osfmk/mach/Makefile")).unwrap();
        let named: Vec<String> = stems(&text)
            .into_iter()
            .filter(|stem| {
                src.join("osfmk/mach")
                    .join(format!("{stem}.defs"))
                    .is_file()
            })
            .collect();
        assert!(named.len() >= 30, "{} interfaces", named.len());
        let out = Path::new("/out");
        let mut tools = BTreeMap::new();
        tools.insert("mig".to_string(), PathBuf::from("/mig"));
        let edges = plan(&src, out, "arm64-ravynos", Path::new("/h"), &tools).unwrap();
        let mig_runs = edges.iter().filter(|e| e.argv[0] == "/mig").count();
        let mach_runs = edges
            .iter()
            .filter(|e| e.argv[0] == "/mig" && e.argv.iter().any(|a| a.contains("osfmk/mach")))
            .count();
        assert_eq!(
            mach_runs,
            2 * named.len(),
            "two mig runs per mach interface"
        );
        assert!(
            mig_runs > mach_runs,
            "the other osfmk interfaces are planned"
        );
        // `device`, `kextd` and `UserNotification` name their outputs in their
        // own rules, and no name follows the mach convention.
        for (dir, header) in [
            ("device", "device_server.h"),
            ("kextd", "kextd_mach.h"),
            ("UserNotification", "UNDReplyServer.h"),
        ] {
            let wanted = format!("{dir}/{header}");
            assert!(
                edges
                    .iter()
                    .any(|e| e.outputs.iter().any(|o| o.ends_with(&wanted))),
                "{dir}/{header} is never generated"
            );
        }
        // `resource_notify.defs` imports two headers under the SDK's
        // `<System/mach/…>` name; each gets an alias edge beside the runs.
        let aliases: Vec<&Generate> = edges.iter().filter(|e| e.argv[1] == "--export").collect();
        assert_eq!(aliases.len(), 2, "{:?}", aliases.len());
        assert!(aliases
            .iter()
            .all(|e| e.outputs[0].display().to_string().contains("System/mach/")));
        assert_eq!(
            edges[0].inputs[0],
            src.join("osfmk/mach").join(format!("{}.defs", named[0]))
        );
        // `osfmk/mach/Makefile:442-460`: the kernel-user run writes the client
        // header and `_user.c`, the kernel server run the server source and its
        // header.
        assert_eq!(
            edges[0].outputs,
            vec![
                out.join(format!("mach/{}.h", named[0])),
                out.join(format!("mach/{}_user.c", named[0])),
            ]
        );
        assert_eq!(
            edges[1].outputs,
            vec![
                out.join(format!("mach/{}_server.c", named[0])),
                out.join(format!("mach/{}_server.h", named[0])),
            ]
        );
        assert!(
            !edges[0].argv.contains(&"-DKERNEL_SERVER=1".to_string())
                && edges[0].argv.contains(&"-DKERNEL_USER=1".to_string()),
            "the client run must not be built as the server: {:?}",
            edges[0].argv
        );
        assert!(
            edges[1].argv.contains(&"-DKERNEL_SERVER=1".to_string())
                && !edges[1].argv.contains(&"-DKERNEL_USER=1".to_string()),
            "the server run must not be built as the client: {:?}",
            edges[1].argv
        );
        assert_eq!(edges[0].argv[1], "-arch");
        assert_eq!(edges[0].argv[2], "arm64");
        assert!(edges[0].argv.contains(&"-DKERNEL".to_string()));
        assert!(edges[0].argv[3].starts_with("-I"));
        for edge in &edges {
            for path in &edge.outputs {
                assert!(
                    !path.starts_with(&src),
                    "{} writes into the tree",
                    path.display()
                );
            }
        }
    }

    /// The lookup is a pure directory walk — bootstrapped bin first, then PATH
    /// — so it needs no shell and cannot depend on `command -v` behaviour.
    #[test]
    fn the_lookup_prefers_the_bootstrapped_bin() {
        let dir = crate::test_dir("mig-lookup");
        let boot = dir.join("boot");
        let onpath = dir.join("path");
        std::fs::create_dir_all(&boot).unwrap();
        std::fs::create_dir_all(&onpath).unwrap();
        std::fs::write(onpath.join("mig"), "").unwrap();
        // An empty bootstrapped bin falls through to PATH rather than failing.
        assert_eq!(
            resolve("mig", Some(&boot), Some(onpath.as_os_str())),
            Some(onpath.join("mig"))
        );
        std::fs::write(boot.join("mig"), "").unwrap();
        assert_eq!(
            resolve("mig", Some(&boot), Some(onpath.as_os_str())),
            Some(boot.join("mig"))
        );
        assert_eq!(
            resolve("mig", None, Some(onpath.as_os_str())),
            Some(onpath.join("mig"))
        );
        assert_eq!(resolve("mig", None, None), None);
    }

    /// No `mig` in the request, no edges: the plan never names a tool that
    /// does not run.
    #[test]
    fn without_mig_nothing_is_planned() {
        let out = plan(
            &kernel(),
            Path::new("/out"),
            "arm64-ravynos",
            Path::new("/h"),
            &BTreeMap::new(),
        )
        .unwrap();
        assert!(out.is_empty());
    }

    /// mig really writes what the plan says: `task.defs` becomes `task.h`,
    /// `task_user.c` and `task_server.c`. Skipped, with a note, when the host
    /// has no mig.
    #[test]
    fn mig_writes_the_task_interface() {
        let Some(mig) = mig() else {
            eprintln!("skipping: no mig on this host");
            return;
        };
        let src = kernel();
        let out = crate::test_dir("mig-task");
        let mut tools = BTreeMap::new();
        tools.insert("mig".to_string(), mig);
        let edges = plan(&src, &out, "arm64-ravynos", Path::new("/h"), &tools).unwrap();
        let task: Vec<&Generate> = edges
            .iter()
            .filter(|edge| edge.inputs[0].ends_with("task.defs"))
            .collect();
        assert_eq!(task.len(), 2, "the header run and the server-header run");
        for edge in &task {
            // The hook's runner creates each output's directory (main.rs:195);
            // mig itself does not.
            for path in &edge.outputs {
                std::fs::create_dir_all(path.parent().unwrap()).unwrap();
            }
            let run = std::process::Command::new(&edge.argv[0])
                .args(&edge.argv[1..])
                .current_dir(&out)
                .output()
                .unwrap();
            assert!(
                run.status.success(),
                "{}",
                String::from_utf8_lossy(&run.stderr)
            );
            for path in &edge.outputs {
                assert!(path.is_file(), "{}", path.display());
            }
        }
        let server_header = std::fs::read_to_string(out.join("mach/task_server.h")).unwrap();
        assert!(
            server_header.contains("task_server"),
            "no server side in task_server.h"
        );
        let user_header = std::fs::read_to_string(out.join("mach/task.h")).unwrap();
        assert!(
            user_header.contains("_task_user_"),
            "no user side in task.h"
        );
    }

    /// The kernel's `KERNEL_PRIVATE` definition reaches mig: `upl_t` lives
    /// inside `#ifdef KERNEL_PRIVATE` in `mach_types.defs`, so a run without
    /// it stops at "type `upl_t` not defined" and `upl.h` never appears.
    /// Skipped, with a note, when the host has no mig.
    #[test]
    fn mig_carries_the_kernels_kernel_private_definitions() {
        let Some(mig) = mig() else {
            eprintln!("skipping: no mig on this host");
            return;
        };
        let src = kernel();
        let out = crate::test_dir("mig-upl");
        let mut tools = BTreeMap::new();
        tools.insert("mig".to_string(), mig);
        let edges = plan(&src, &out, "arm64-ravynos", Path::new("/h"), &tools).unwrap();
        let header = edges
            .iter()
            .find(|edge| edge.inputs[0].ends_with("upl.defs"))
            .expect("upl.defs is in the Makefile's list");
        for path in &header.outputs {
            std::fs::create_dir_all(path.parent().unwrap()).unwrap();
        }
        let run = std::process::Command::new(&header.argv[0])
            .args(&header.argv[1..])
            .current_dir(&out)
            .output()
            .unwrap();
        assert!(
            run.status.success(),
            "{}",
            String::from_utf8_lossy(&run.stderr)
        );
        let text = std::fs::read_to_string(out.join("mach/upl.h")).unwrap();
        assert!(text.contains("upl_t"), "upl_t is not in upl.h");
    }
}
