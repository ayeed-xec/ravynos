// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `doconf` (WP1.5): the per-component config file and the option headers.
//!
//! `SETUP/config/doconf` builds `<objdir>/config.<SYS>_<CPU>` out of
//! `config/MASTER` and `config/MASTER.<cpu>.<platform>`: it writes the two
//! masters, a `+<SYS>` marker line and the two masters again into the vendored
//! `unifdef` (doconf:209-212), then keeps, for every line after the marker,
//! only the lines whose trailing `<attributes>` comment matches the marker's
//! attributes (doconf:213-288, the `sed` and `awk` pair). `config` then walks
//! the component's `conf/files` and `conf/files.<machine>` (`mkmakefile.c:281`,
//! `read_files`) and writes one header per `OPTIONS/<name> optional <name>`
//! entry: `#define <NAME> <0|1>`, 1 when the option is on (`mkheaders.c:118`,
//! `do_header`), plus `meta_features.h` holding one `#include <name.h>` per
//! header (`mkheaders.c:199`). `osfmk/kern/assert.h:75` includes
//! `<mach_assert.h>` under MACH_KERNEL_PRIVATE and `bsd/conf/Makefile.template`
//! force-includes `meta_features.h`, so no kernel source compiles without them.
//!
//! The two steps are one edge per component, as `doconf` runs once per
//! `conf/Makefile` (bsd/conf/Makefile:26). The hook writes them itself
//! (`xnuhook --doconf`): csh, sed and awk are XNU host tools we do not ship,
//! and the attribute expansion is a page of logic that a test can pin.

use crate::Generate;
use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

/// `makedefs/MakeInc.def:78`: the components that carry a `conf/files`.
pub const COMPONENTS: &[&str] = &[
    "osfmk", "bsd", "libkern", "iokit", "pexpert", "libsa", "security", "san",
];

/// `PLATFORM` for a ravynOS kernel: the only platform master the tree carries
/// under another name is `config/MASTER.<cpu>.MacOSX` (S05 pins MacOSX).
pub const PLATFORM: &str = "MacOSX";

/// The defines `doconf` passes to `unifdef` for a build without a SoC
/// (`-soc`), which is what rv asks for: `PLATFORM` as written, `CPU` in lower
/// case, and the build's `SYS` (doconf:211-212).
fn defines(sys: &str, arch: &str) -> Vec<String> {
    vec![
        format!("-DPLATFORM_{PLATFORM}"),
        format!("-DCPU_{arch}"),
        // doconf passes `-DSOC_CONFIG_$SOC_CONFIG`, and the Makefiles leave
        // SOC_CONFIG empty when the board names none.
        String::from("-DSOC_CONFIG_"),
        format!("-DSYS_{sys}"),
    ]
}

/// The machine name doconf derives from `MACHINE` (doconf:180): `arm64`.
fn machine(target: &str) -> &str {
    target.split('-').next().unwrap_or(target)
}

/// `SYSID` (doconf:202): `RELEASE_ARM64`.
fn sysid(target: &str, config: &str) -> String {
    format!("{config}_{}", machine(target).to_uppercase())
}

/// `MASTER` and the machine master doconf picks (doconf:185-196): the search
/// list starts at `MASTER.<cpu>.<soc>.<platform>`, and with `SOC_CONFIG` empty
/// its first two entries cannot exist, leaving `MASTER.<cpu>.<platform>`.
fn masters(tree: &Path, target: &str) -> Result<(PathBuf, PathBuf), String> {
    let dir = tree.join("config");
    let master = dir.join("MASTER");
    if !master.is_file() {
        return Err(format!(
            "E-HOOK-DOCONF: {} is not a file, so there is no master config",
            master.display()
        ));
    }
    let cpu = machine(target);
    for name in [format!("MASTER.{cpu}.{PLATFORM}"), format!("MASTER.{cpu}")] {
        let candidate = dir.join(&name);
        if candidate.is_file() {
            return Ok((master, candidate));
        }
    }
    Err(format!(
        "E-HOOK-DOCONF: {} holds no MASTER.{cpu}.{PLATFORM} or MASTER.{cpu}",
        dir.display()
    ))
}

/// A component's file lists in the order `read_files` opens them
/// (`mkmakefile.c:296`): `files`, then `files.<machine>`.
fn lists(tree: &Path, component: &str, target: &str) -> Vec<PathBuf> {
    let dir = tree.join(component).join("conf");
    vec![
        dir.join("files"),
        dir.join(format!("files.{}", machine(target))),
    ]
}

/// The option names a component's file lists account headers for: the
/// dependency of every `OPTIONS/<name> optional <dep>` entry, in file order
/// and without repeats (`mkmakefile.c:360`, `:436`).
fn entries(tree: &Path, component: &str, target: &str) -> Result<Vec<String>, String> {
    let mut seen = BTreeSet::new();
    let mut names = Vec::new();
    let mut any = false;
    for list in lists(tree, component, target) {
        let text = match std::fs::read_to_string(&list) {
            Ok(text) => text,
            Err(_) => continue,
        };
        any = true;
        for line in text.lines() {
            let mut words = line.split_whitespace();
            let (Some(entry), Some(kind), Some(dep)) = (words.next(), words.next(), words.next())
            else {
                continue;
            };
            if !entry.starts_with("OPTIONS/") {
                continue;
            }
            if kind != "optional" {
                return Err(format!(
                    "E-HOOK-DOCONF: {} names {entry} {kind}; OPTIONS entries are optional",
                    list.display()
                ));
            }
            if seen.insert(entry.to_string()) {
                names.push(dep.to_string());
            }
        }
    }
    if !any {
        return Err(format!(
            "E-HOOK-DOCONF: {} carries no conf/files to read",
            tree.join(component).display()
        ));
    }
    Ok(names)
}

/// Splits one post-marker line into its attributes and its text, the way
/// doconf's `sed` does: a trailing `# <a,b>` comment becomes the attribute
/// list (`s;^\([^#]*\).*#[ \t]*<\(.*\)>[ \t]*$;\2#\1;`), any other comment is
/// dropped (`s;\([^#]*\).*;#\1;`), and trailing blanks go.
fn split_line(line: &str) -> (Option<String>, String) {
    let attrs = match line.rfind('#') {
        Some(at) => {
            let tail = &line[at + 1..];
            let tail = tail.trim_start_matches([' ', '\t']);
            match tail.strip_prefix('<').and_then(|t| t.strip_suffix('>')) {
                Some(inner) if !inner.contains('>') => {
                    let attrs = inner.trim_end_matches([' ', '\t']).to_string();
                    let text = line[..at].trim_end_matches([' ', '\t']).to_string();
                    return (Some(attrs), text);
                }
                _ => None,
            }
        }
        None => None,
    };
    let text = match line.find('#') {
        Some(at) => &line[..at],
        None => line,
    };
    (attrs, text.trim_end_matches([' ', '\t']).to_string())
}

/// Attribute definitions from the lines before the marker: doconf's `sed`
/// keeps only the comment lines there and rewrites `# NAME = [ a b c ]` as
/// `NAME# a b c` (`s;^# *\([^ ]*\)[ ]*=[ ]*\[\(.*\)\].*;\1#\2;`).
fn definitions(head: &str) -> BTreeMap<String, Vec<String>> {
    let mut defs = BTreeMap::new();
    for line in head.lines() {
        if !line.starts_with('#') {
            continue;
        }
        let line = line.replace('\t', " ");
        let Some(rest) = line.strip_prefix('#') else {
            continue;
        };
        let rest = rest.trim_start_matches(' ');
        let Some((name, value)) = rest.split_once('=') else {
            continue;
        };
        let name = name.trim_end();
        if name.is_empty() || name.contains(' ') {
            continue;
        }
        let value = value.trim_start_matches(' ');
        let Some(value) = value.strip_prefix('[') else {
            continue;
        };
        let Some(end) = value.rfind(']') else {
            continue;
        };
        let members: Vec<String> = value[..end].split_whitespace().map(String::from).collect();
        defs.insert(name.to_string(), members);
    }
    defs
}

/// The attributes the marker line's `+<SYS>` selects, and their children, the
/// way doconf's `awk` expands them (`m[$1] = m[$1] " " $2`, then one flag per
/// leaf). An alias sets no flag of its own, only its leaves; a cycle would
/// recurse forever in the awk too, so the depth is bounded.
fn expand(
    flags: &mut BTreeMap<String, char>,
    defs: &BTreeMap<String, Vec<String>>,
    name: &str,
    sign: char,
    depth: usize,
) {
    if depth > 32 {
        return;
    }
    match defs.get(name) {
        Some(members) => {
            for member in members {
                expand(flags, defs, member, sign, depth + 1);
            }
        }
        None => {
            flags.insert(name.to_string(), sign);
        }
    }
}

/// The config text doconf leaves after the attribute expansion: the lines
/// after the `+<SYS>` marker whose `<attributes>` comment the marker selects
/// (doconf:213-288). A line with no attributes is kept; an empty or comment
/// line is skipped; a `!` line is dropped, since the sed turns it into an
/// attribute lookup that never matches.
pub fn expand_attributes(text: &str) -> String {
    let mut out = String::new();
    let mut lines = text.lines();
    let mut head = String::new();
    let mut marker: Option<String> = None;
    for line in lines.by_ref() {
        if let Some(rest) = line.strip_prefix('+') {
            marker = Some(rest.to_string());
            break;
        }
        head.push_str(line);
        head.push('\n');
    }
    let Some(marker) = marker else {
        return out;
    };
    let defs = definitions(&head);
    let mut flags = BTreeMap::new();
    for name in marker.split(',').map(str::trim) {
        if !name.is_empty() {
            expand(&mut flags, &defs, name, '+', 0);
        }
    }
    for line in lines {
        if line.starts_with('#') || line.is_empty() {
            continue;
        }
        let (attrs, text) = split_line(line);
        if text.starts_with('!') {
            continue;
        }
        let keep = match attrs {
            None => true,
            Some(attrs) => attrs
                .split(',')
                .any(|attr| flags.get(attr.trim()) == Some(&'+')),
        };
        if keep {
            out.push_str(&text);
            out.push('\n');
        }
    }
    out
}

/// The option names the config turns on: every word after `options`, before
/// any `=`, upper-cased the way `config`'s option table compares them
/// (doconf's output is what `config` reads, and `mkmakefile.c:436` looks the
/// option up with `allCaps`). `MACH_ASSERT` is the spelling both sides use.
/// Options the config turns on that this target must not define, each because
/// the board it builds for has no hardware behind it: `CONFIG_CPU_COUNTERS`
/// compiles `cpc_arm64.h`, whose `CPMU_PMC_COUNT` (`osfmk/arm64/cpc_arm64.h:48`)
/// only the Apple boards in `pexpert/arm64/*.h` define — `VMAPPLE.h`, the board
/// both ravynOS targets build for, carries no CPMU.
pub const NOT_DEFINED: &[&str] = &["CONFIG_CPU_COUNTERS"];

pub fn options(config: &str) -> BTreeSet<String> {
    let mut names = BTreeSet::new();
    for line in config.lines() {
        let mut words = line.split_whitespace();
        match words.next() {
            Some("options") | Some("option") => {}
            _ => continue,
        }
        for word in words {
            if word.starts_with('#') {
                break;
            }
            let name = word.split('=').next().unwrap_or(word);
            if name.is_empty() || NOT_DEFINED.contains(&name) {
                continue;
            }
            names.insert(name.to_uppercase());
        }
    }
    names
}

/// `mkmakefile.c:196-206`: the `options` lines become `CONFIG_DEFINES`, one
/// `-D<NAME>` per option and `-D<NAME>="<value>"` when the line gives one. The
/// kernel reads them before any source does, which is why `sched_prim.h:869`
/// sees `CONFIG_SCHED_TIMESHARE_CORE` instead of nothing.
pub fn config_defines(config: &str) -> Vec<String> {
    let mut out = Vec::new();
    for line in config.lines() {
        let mut rest = line.trim_start();
        let keyword = rest.split_whitespace().next().unwrap_or_default();
        if keyword != "options" && keyword != "option" {
            continue;
        }
        rest = &rest[keyword.len()..];
        for word in option_words(rest) {
            match word.split_once('=') {
                // `config/MASTER` quotes a value that holds spaces
                // (`CONFIG_NMBCLUSTERS="((1024 * 512) / MCLBYTES)"`); the
                // quotes are the lexer's, not the compiler's.
                Some((name, value)) => {
                    if NOT_DEFINED.contains(&name) {
                        continue;
                    }
                    out.push(format!("-D{name}={}", value.trim_matches('"')));
                }
                None if NOT_DEFINED.contains(&word.as_str()) => {}
                None => out.push(format!("-D{word}")),
            }
        }
    }
    out
}

/// The words of an option line: a quoted value stays one word and a `#` that
/// is not inside quotes starts the comment.
fn option_words(text: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut current = String::new();
    let mut quoted = false;
    for c in text.chars() {
        match c {
            '"' => {
                quoted = !quoted;
                current.push(c);
            }
            '#' if !quoted => break,
            c if c.is_whitespace() && !quoted => {
                if !current.is_empty() {
                    out.push(std::mem::take(&mut current));
                }
            }
            c => current.push(c),
        }
    }
    if !current.is_empty() {
        out.push(current);
    }
    out
}

/// `do_header`'s body (`mkheaders.c:199`): `#define <NAME> <count>`, and the
/// `meta_features.h` line that names the header. The macro skips the `N` that
/// `tomacro` prints for a device entry because an `OPTIONS` header has no
/// device, so `mach_assert` is `MACH_ASSERT` and not `NMACH_ASSERT`.
fn header_content(name: &str, count: usize) -> String {
    format!("#define {} {count}\n", name.to_uppercase())
}

/// Runs one component's doconf: reads the masters, expands them with the
/// vendored `unifdef`, then writes the config file, the option headers and
/// `meta_features.h` into `dest`.
pub fn doconf(
    tree: &Path,
    dest: &Path,
    component: &str,
    sys: &str,
    arch: &str,
    unifdef: &Path,
) -> Result<(), String> {
    let target = format!("{arch}-ravynos");
    let (master, master_cpu) = masters(tree, &target)?;
    let read = |path: &Path| -> Result<String, String> {
        std::fs::read_to_string(path)
            .map_err(|e| format!("E-HOOK-DOCONF: cannot read {}: {e}", path.display()))
    };
    let body = format!("{}{}", read(&master)?, read(&master_cpu)?);

    // doconf:209-212: masters, the marker, then the masters again, so the
    // definitions region keeps its comments before the `+<SYS>` line.
    let input = format!("{body}+{sys}\n{body}");
    let mut child = Command::new(unifdef)
        .args(["-t"])
        .args(defines(sys, arch))
        .arg("-")
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .map_err(|e| format!("E-HOOK-DOCONF: cannot run {}: {e}", unifdef.display()))?;
    {
        use std::io::Write;
        let stdin = child
            .stdin
            .as_mut()
            .ok_or("E-HOOK-DOCONF: unifdef has no stdin")?;
        stdin
            .write_all(input.as_bytes())
            .map_err(|e| format!("E-HOOK-DOCONF: cannot feed unifdef: {e}"))?;
    }
    let output = child
        .wait_with_output()
        .map_err(|e| format!("E-HOOK-DOCONF: unifdef did not finish: {e}"))?;
    if !output.status.success() {
        return Err(format!(
            "E-HOOK-DOCONF: unifdef exited {} on {}",
            output.status,
            master.display()
        ));
    }
    let text = String::from_utf8(output.stdout)
        .map_err(|_| String::from("E-HOOK-DOCONF: unifdef wrote no UTF-8"))?;
    let config = expand_attributes(&text);
    if config.trim().is_empty() {
        return Err(format!(
            "E-HOOK-DOCONF: {sys} selects no line of {}",
            master.display()
        ));
    }

    std::fs::create_dir_all(dest)
        .map_err(|e| format!("E-HOOK-DOCONF: cannot make {}: {e}", dest.display()))?;
    let write = |name: &str, content: String| -> Result<(), String> {
        let path = dest.join(name);
        std::fs::write(&path, content)
            .map_err(|e| format!("E-HOOK-DOCONF: cannot write {}: {e}", path.display()))
    };

    let enabled = options(&config);
    let names = entries(tree, component, &target)?;
    let mut meta = String::new();
    for name in &names {
        let count = usize::from(enabled.contains(&name.to_uppercase()));
        write(&format!("{name}.h"), header_content(name, count))?;
        meta.push_str(&format!("#include <{name}.h>\n"));
    }
    write("meta_features.h", meta)?;
    write(
        "config.defines",
        format!("{}\n", config_defines(&config).join("\n")),
    )?;
    write(&format!("config.{}", sysid(&target, sys)), config)?;
    Ok(())
}

/// The plan's doconf edges, one per component. `dest` is
/// `<out>/config/<component>`, the include root the compile edges take.
pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    sys: &str,
    hook: &Path,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Generate>, String> {
    let unifdef = tools
        .get("unifdef")
        .ok_or("E-HOOK-TOOL: the request names no unifdef")?;
    let (master, master_cpu) = masters(src, target)?;
    let id = sysid(target, sys);
    let mut edges = Vec::new();
    for component in COMPONENTS {
        let lists = lists(src, component, target);
        if !lists[0].is_file() {
            return Err(format!(
                "E-HOOK-DOCONF: {} is not a file, so doconf has nothing to read",
                lists[0].display()
            ));
        }
        let names = entries(src, component, target)?;
        let dest = out.join("config").join(component);
        let mut outputs = Vec::new();
        for name in &names {
            outputs.push(dest.join(format!("{name}.h")));
        }
        outputs.push(dest.join("meta_features.h"));
        outputs.push(dest.join(format!("config.{id}")));
        let mut inputs = vec![master.clone(), master_cpu.clone(), unifdef.clone()];
        inputs.extend(lists.iter().filter(|p| p.is_file()).cloned());
        edges.push(Generate {
            outputs,
            inputs,
            argv: vec![
                hook.display().to_string(),
                String::from("--doconf"),
                src.display().to_string(),
                out.display().to_string(),
                component.to_string(),
                sys.to_string(),
                machine(target).to_string(),
                unifdef.display().to_string(),
            ],
        });
    }
    Ok(edges)
}

#[cfg(test)]
mod tests {
    use super::*;

    const FIXTURE: &str = "\
#
#  BASE =      [ base_common base_other ]
#  DEVELOPMENT = [ base development mach_assert ]
#  RELEASE =     [ base ]
#  shared =    [ root ]
#
# The marker line follows.
+DEVELOPMENT
options		BASE	# a comment	# <base>
options		MACH_ASSERT	#		# <mach_assert>
options		SHARED	#		# <shared>
options		ALWAYS	this one has no attribute
# a comment line is dropped
options		NOTSELECTED	#		# <development_only_release>
";

    /// `options` lines become the kernel's `CONFIG_DEFINES`, and a line's
    /// trailing comment is not an option (`config/MASTER:677`).
    #[test]
    fn options_become_config_defines() {
        let config = "\
options\t\tCONFIG_SCHED_TIMESHARE_CORE\t# <config_sched_timeshare_core>
options\t\tCONFIG_MAX_CLUSTERS=2
options\t\tCONFIG_NMBCLUSTERS=\"((1024 * 512) / MCLBYTES)\"
makeoptions\tCONF_MYFLAG
";
        assert_eq!(
            config_defines(config),
            vec![
                "-DCONFIG_SCHED_TIMESHARE_CORE",
                "-DCONFIG_MAX_CLUSTERS=2",
                "-DCONFIG_NMBCLUSTERS=((1024 * 512) / MCLBYTES)",
            ]
        );
    }

    #[test]
    fn definitions_come_from_the_comment_lines() {
        let head = FIXTURE.split("+DEVELOPMENT").next().unwrap();
        let defs = definitions(head);
        assert_eq!(defs["BASE"], vec!["base_common", "base_other"]);
        assert_eq!(
            defs["DEVELOPMENT"],
            vec!["base", "development", "mach_assert"]
        );
        assert_eq!(defs["RELEASE"], vec!["base"]);
    }

    #[test]
    fn the_marker_selects_the_attributed_lines_and_drops_comments() {
        let text = expand_attributes(FIXTURE);
        assert!(text.contains("options\t\tBASE\t"));
        assert!(text.contains("options\t\tMACH_ASSERT"));
        assert!(text.contains("ALWAYS"), "a line with no attribute stays");
        assert!(!text.contains("# a comment line"), "comments are dropped");
        assert!(
            !text.contains("NOTSELECTED"),
            "an attribute the marker does not select is dropped"
        );
    }

    #[test]
    fn a_release_marker_drops_mach_assert() {
        let text = expand_attributes(&FIXTURE.replace("+DEVELOPMENT", "+RELEASE"));
        assert!(!text.contains("MACH_ASSERT"));
        assert!(text.contains("options\t\tBASE"));
    }

    #[test]
    fn the_option_table_is_upper_cased_and_stops_at_a_value() {
        let names = options("options\tMACH_ASSERT\t#\noptions\tFOO=1 BAR\nmakeoptions\tBAZ\n");
        assert!(names.contains("MACH_ASSERT"));
        assert!(names.contains("FOO"));
        assert!(names.contains("BAR"));
        assert!(!names.contains("BAZ"), "a makeoption is not an option");
    }

    #[test]
    fn a_header_names_its_macro_without_the_device_n() {
        assert_eq!(header_content("mach_assert", 0), "#define MACH_ASSERT 0\n");
        assert_eq!(header_content("mach_assert", 1), "#define MACH_ASSERT 1\n");
    }

    #[test]
    fn the_tree_carries_the_masters_and_lists_the_plan_needs() {
        let repo = Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .unwrap()
            .parent()
            .unwrap();
        let tree = repo.join("Kernel").join("xnu");
        let (master, master_cpu) = masters(&tree, "arm64-ravynos").expect("masters");
        assert!(master.ends_with("config/MASTER"));
        assert!(master_cpu.ends_with("config/MASTER.arm64.MacOSX"));
        let names = entries(&tree, "osfmk", "arm64-ravynos").expect("entries");
        assert!(names.iter().any(|n| n == "mach_assert"), "{names:?}");
        assert_eq!(
            names.iter().filter(|n| *n == "mach_assert").count(),
            1,
            "no header is written twice"
        );
    }

    #[test]
    fn the_marker_is_the_only_thing_that_stops_the_scan() {
        assert_eq!(expand_attributes("no marker here\n"), "");
    }
}
