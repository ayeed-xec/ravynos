// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Compile edges (WP1.5): XNU's sources, its include roots and the flags
//! `makedefs/MakeInc.cmd` gives each file. The hook plans the object at
//! `<out>/obj/<source relative to out>.o` (S01) and rv's `cc` rule builds it.
//!
//! One component at a time. `libkern` is first because its sources need
//! nothing from the SDK's kernel include root; `osfmk` reaches
//! `thread_urgency_t` (`osfmk/kern/machine.h:130`) and `CPMU_PMC_COUNT`
//! (`osfmk/arm64/cpc_arm64.h:48`) first, which GAP-69 names, and planning an
//! edge that cannot build is what the hook refuses to do.
//!
//! The selection is `conf/files` and `conf/files.<machine>` (`read_files`,
//! `SETUP/config/mkmakefile.c:281`): an entry is taken when it says
//! `standard`, and skipped when it says `optional` (no option table is read
//! here yet) or when the file is not in the tree — that is what the prune list
//! leaves behind, and `libkern/kxld/WKdm*.c` are named holes, not flags.
//!
//! The include order is `MakeInc.def:1224-1240`: `INCFLAGS_LOCAL` (the
//! component's config directory), `INCFLAGS_GEN` (`-I<src>/<comp>` and
//! `-I<out>/EXPORT_HDRS/<comp>`), `INCFLAGS_IMPORT` (every other component's
//! export directory), `INCFLAGS_EXTERN` (`-I<src>/EXTERNAL_HEADERS`) and
//! `INCFLAGS_MAKEFILE`. Two roots are not in that list and are measured needs:
//! `-I<out>` answers `<mach/task.h>` with the mig output, and `-I<src>/bsd`
//! answers `<machine/types.h>` with `bsd/machine/types.h` before
//! `osfmk/libsa/machine`'s boot copy can be found. The defines are `DEFINES`
//! (`MakeInc.def:157`) and the arch list (`MakeInc.def:432`, `:471`), minus
//! the ones whose value is a make variable this step does not resolve.

use crate::Compile;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

/// The components whose compile edges this step plans. Empty until a
/// component's every selected source builds: the whole-tree build has to end
/// with the one documented `E-NOT-BUILT` (exit 3, `Tools/ci/gates.sh:158`), and
/// a compile edge that fails turns it into exit 1. Measured this wave with the
/// flags below, `libkern`'s 31 `standard` sources give 2 objects and stop on
/// four holes, each named in `Docs/design/STATUS.md`: `osfmk/kern` is not
/// exported (`<kern/priority_queue.h>`), the arm64 board defines are missing
/// (`osfmk/arm64/proc_reg.h:255`, `processor not supported`), `libkern/c++`'s
/// `DriverKit/OSObject.h` has no source in the tree, and two sources reach the
/// SDK names GAP-69 records.
pub const COMPONENTS: &[&str] = &[];

/// `COMPONENT_LIST` (`MakeInc.def:78`), the components whose exported headers
/// are on every compile's include path.
pub const IMPORTED: &[&str] = &[
    "osfmk", "bsd", "libkern", "iokit", "pexpert", "libsa", "security", "san",
];

/// `DEFINES` (`MakeInc.def:157`), without `-Dvolatile=__volatile` (a make
/// variable the shell would eat) and without the `$(...)` entries, which name
/// build state this step does not compute.
const DEFINES: &[&str] = &[
    "-DAPPLE",
    "-DKERNEL",
    "-DKERNEL_PRIVATE",
    "-DXNU_KERNEL_PRIVATE",
    "-DPRIVATE",
    "-D__MACHO__=1",
    "-DXNU_KERN_EVENT_DATA_IS_VLA",
];

/// `CFLAGS_ARM64` (`MakeInc.def:471`), without `-DVM_KERNEL_LINK_ADDRESS` and
/// the `$(ARM64_EXTRA_BUILD_FLAGS)` / `$(CFLAGS_KERNEL)` expansions.
const ARM64_DEFINES: &[&str] = &[
    "-Darm64",
    "-DARM64",
    "-D__ARM64__",
    "-DLP64",
    "-DPAGE_SIZE_FIXED",
    "-D__API__=v4",
];

/// The x86_64 counterpart, `CFLAGS_X86_64` (`MakeInc.def:432`).
const X86_64_DEFINES: &[&str] = &["-Dx86_64", "-DX86_64", "-D__X86_64__", "-DLP64"];

fn machine(target: &str) -> &str {
    target.split('-').next().unwrap_or(target)
}

/// The language id rv's `hook.rs:299` maps to a rule, by extension.
fn language(source: &Path) -> Option<&'static str> {
    Some(match source.extension()?.to_str()? {
        "c" => "c",
        "cc" | "cpp" | "cxx" => "c++",
        "m" => "objective-c",
        "mm" => "objective-c++",
        "S" => "assembler-with-cpp",
        "s" => "assembler",
        _ => return None,
    })
}

/// The `CFLAGS+=` line of a component's `conf/Makefile.template`, split into
/// words: the force-include and the per-component private define live there
/// (`libkern/conf/Makefile.template:19`). `bsd` and `iokit` write the same
/// line across backslash continuations, so a logical line is gathered before
/// it is split.
fn template_flags(conf: &Path) -> Result<Vec<String>, String> {
    let path = conf.join("Makefile.template");
    let text = std::fs::read_to_string(&path)
        .map_err(|e| format!("E-HOOK-COMPILE: cannot read {}: {e}", path.display()))?;
    for joined in logical_lines(&text) {
        let Some(rest) = joined.trim_end().strip_prefix("CFLAGS+=") else {
            continue;
        };
        if !rest.contains("meta_features.h") {
            continue;
        }
        return Ok(rest.split_whitespace().map(String::from).collect());
    }
    Err(format!(
        "E-HOOK-COMPILE: {} has no CFLAGS+= with meta_features.h",
        path.display()
    ))
}

/// `INCFLAGS_MAKEFILE` (`security/conf/Makefile.template:25`), with
/// `$(SOURCE)` expanded to the component's own directory. `security` reaches
/// `<bsd/bsm/audit.h>` through this line, from the source root rather than an
/// export directory, which is why `IMPORTED` alone does not answer it.
fn template_includes(src: &Path, component: &str) -> Vec<String> {
    let conf = src.join(component).join("conf").join("Makefile.template");
    let Ok(text) = std::fs::read_to_string(&conf) else {
        return Vec::new();
    };
    for joined in logical_lines(&text) {
        let Some(rest) = joined.trim_end().strip_prefix("INCFLAGS_MAKEFILE") else {
            continue;
        };
        let Some(rest) = rest.trim_start().strip_prefix('=') else {
            continue;
        };
        let source = src.join(component).display().to_string();
        return rest
            .split_whitespace()
            .map(|word| word.replace("$(SOURCE)", &source))
            .collect();
    }
    Vec::new()
}

/// The text's lines with backslash continuations joined, the way make reads
/// them.
fn logical_lines(text: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut current = String::new();
    for line in text.lines() {
        match line.strip_suffix('\\') {
            Some(head) => {
                current.push_str(head);
                current.push(' ');
            }
            None => {
                if current.is_empty() {
                    out.push(String::from(line));
                } else {
                    current.push_str(line);
                    out.push(std::mem::take(&mut current));
                }
            }
        }
    }
    if !current.is_empty() {
        out.push(current);
    }
    out
}

/// The sources a component's file lists name as `standard`.
///
/// Refused rather than guessed: a keyword that is neither `standard` nor
/// `optional`, and a `standard` entry whose extension has no language id, both
/// stop the plan with the entry named. An entry whose file is not in the tree
/// is skipped: that is a pruned file, and the build is not asked to compile it.
/// `osfmk/corecrypto` is skipped too: those files are Apple's, under the
/// Internal Use License Agreement, and ADR-12 has BoringSSL's `libcc_kext`
/// stand in for them.
fn sources(tree: &Path, component: &str, target: &str) -> Result<Vec<PathBuf>, String> {
    let conf = tree.join(component).join("conf");
    let mut lists = vec![conf.join("files")];
    let arch = conf.join(format!("files.{}", machine(target)));
    if arch.is_file() {
        lists.push(arch);
    }
    let mut out = Vec::new();
    for list in lists {
        let text = std::fs::read_to_string(&list)
            .map_err(|e| format!("E-HOOK-COMPILE: cannot read {}: {e}", list.display()))?;
        for line in text.lines() {
            let line = line.trim_end();
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let mut words = line.split_whitespace();
            let (Some(entry), Some(kind)) = (words.next(), words.next()) else {
                continue;
            };
            if entry.starts_with("OPTIONS/") {
                continue;
            }
            match kind {
                // No option table is read here yet: an optional source waits.
                "optional" => continue,
                "standard" => {}
                other => {
                    return Err(format!(
                        "E-HOOK-COMPILE: {} says {other}, not standard or optional",
                        line
                    ))
                }
            }
            // Apple's corecrypto is not open source — its files carry the
            // Internal Use License Agreement — and ADR-12 replaces it with
            // BoringSSL's `libcc_kext` (`Docs/design/DECISIONS.md:115`), so
            // its sources are never compiled into this kernel.
            if entry.starts_with("osfmk/corecrypto/") {
                continue;
            }
            // File lists name paths from the source root, not from the
            // component: `libkern/conf/files` says `libkern/mkext.c`.
            let source = tree.join(entry);
            if !source.is_file() {
                continue;
            }
            if language(&source).is_none() {
                return Err(format!(
                    "E-HOOK-COMPILE: {} has no language id in rv's table",
                    source.display()
                ));
            }
            out.push(source);
        }
    }
    Ok(out)
}

/// The flags every source of `component` compiles with, in `MakeInc.def`'s
/// order, then the two measured roots, then the defines and the template line.
fn flags(
    src: &Path,
    out: &Path,
    component: &str,
    target: &str,
    board: &str,
) -> Result<Vec<String>, String> {
    let mut flags: Vec<String> = Vec::new();
    let include = |path: PathBuf, flags: &mut Vec<String>| {
        flags.push(String::from("-I"));
        flags.push(path.display().to_string());
    };
    include(out.join("config").join(component), &mut flags);
    // `INCFLAGS_MAKEFILE` follows the component's own config root
    // (`MakeInc.def:1224-1240`); its words already carry their `-I`.
    flags.extend(template_includes(src, component));
    let glue = out.join("config").join("machine");
    if glue.is_dir() {
        include(glue, &mut flags);
    }
    // mig writes `<out>/mach/task.h`, so `<out>` is the root that answers
    // `<mach/task.h>`.
    include(out.to_path_buf(), &mut flags);
    include(src.join(component), &mut flags);
    // `<machine/types.h>`: `bsd/machine/types.h` is the kernel's copy, and it
    // has to be found before `osfmk/libsa/machine`'s boot copy.
    include(src.join("bsd"), &mut flags);
    for imported in IMPORTED {
        include(out.join("EXPORT_HDRS").join(imported), &mut flags);
    }
    include(src.join("EXTERNAL_HEADERS"), &mut flags);
    // The machine glue is written as thin headers that include their
    // arch-local sibling (`osfmk/machine/trap.h` includes `arm/trap.h`), so
    // the osfmk source root is on every compile's path, not only osfmk's.
    include(src.join("osfmk"), &mut flags);
    // `<pexpert/arm64/board_config.h>` and its neighbours are in the source
    // tree but not exported yet, so each component's source root follows its
    // export directory: a header the export step does not carry is still found
    // where XNU keeps it, and an exported one still wins.
    for imported in IMPORTED {
        if *imported != component {
            include(src.join(imported), &mut flags);
        }
    }
    if component == "osfmk" {
        include(src.join("osfmk").join("libsa"), &mut flags);
    }
    for define in DEFINES {
        flags.push(String::from(*define));
    }
    match machine(target) {
        "arm64" => flags.extend(ARM64_DEFINES.iter().map(|d| String::from(*d))),
        "x86_64" => flags.extend(X86_64_DEFINES.iter().map(|d| String::from(*d))),
        other => {
            return Err(format!(
                "E-HOOK-COMPILE: no define list for {other}; MakeInc.def names arm64 and x86_64"
            ))
        }
    }
    flags.extend(crate::boards::defines(target, board)?);
    flags.extend(template_flags(&src.join(component).join("conf"))?);
    // `CONFIG_DEFINES` (`mkmakefile.c:196-206`), which doconf writes beside the
    // option headers: without it no `CONFIG_SCHED_*` reaches a source and
    // `osfmk/kern/sched_prim.h:869` refuses every osfmk compile.
    let config_defines = out.join("config").join(component).join("config.defines");
    if let Ok(text) = std::fs::read_to_string(&config_defines) {
        // One definition per line: a value may hold spaces
        // (`CONFIG_NMBCLUSTERS`), so the file cannot be split on whitespace.
        flags.extend(
            text.lines()
                .map(str::trim)
                .filter(|line| !line.is_empty())
                .map(String::from),
        );
    }
    Ok(flags)
}

/// The compile edges for `COMPONENTS`, or none when the request names no `cc`
/// (the plan stays readable without a compiler).
pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    board: &str,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Compile>, String> {
    if !tools.contains_key("cc") {
        return Ok(Vec::new());
    }
    let mut edges = Vec::new();
    for component in COMPONENTS {
        let list = sources(src, component, target)?;
        // `san/conf/files` names only `optional` entries, so a component with
        // no `standard` source plans no edge rather than failing: the build is
        // not asked for something the file lists do not ask to compile.
        if list.is_empty() {
            continue;
        }
        let flags = flags(src, out, component, target, board)?;
        for source in list {
            let lang = language(&source)
                .ok_or_else(|| format!("E-HOOK-COMPILE: {} has no language", source.display()))?;
            edges.push(Compile {
                source,
                lang: String::from(lang),
                flags: flags.clone(),
            });
        }
    }
    Ok(edges)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tree() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .join("Kernel")
            .join("xnu")
    }

    #[test]
    fn libkern_selects_every_standard_entry_that_is_in_the_tree() {
        let tree = tree();
        let got = sources(&tree, "libkern", "arm64-ravynos").expect("sources");
        let text = std::fs::read_to_string(tree.join("libkern/conf/files")).unwrap();
        let mut wanted = 0;
        for line in text.lines() {
            let mut words = line.split_whitespace();
            let (Some(entry), Some(kind)) = (words.next(), words.next()) else {
                continue;
            };
            if kind == "standard" && tree.join(entry).is_file() {
                wanted += 1;
            }
        }
        assert!(wanted > 0, "the list names standard sources");
        assert_eq!(got.len(), wanted, "n standard entries in the tree");
        assert!(got.iter().all(|s| s.is_file()));
    }

    #[test]
    fn the_flags_follow_makeincs_order_and_carry_the_template_line() {
        let src = tree();
        let out = PathBuf::from("/obj");
        let flags = flags(&src, &out, "libkern", "arm64-ravynos", "RVVIRT").expect("flags");
        let text = flags.join(" ");
        let config = flags
            .iter()
            .position(|f| f == "/obj/config/libkern")
            .unwrap();
        let export = flags
            .iter()
            .position(|f| f == "/obj/EXPORT_HDRS/osfmk")
            .unwrap();
        assert!(config < export, "the component's config root comes first");
        assert!(text.contains("-include meta_features.h"));
        assert!(text.contains("-DLIBKERN_KERNEL_PRIVATE"));
        assert!(text.contains("-D__ARM64__"));
        assert!(text.contains(&format!("-I {}", src.join("bsd").display())));
    }

    #[test]
    fn no_cc_means_no_compile_edge() {
        let src = tree();
        let out = PathBuf::from("/obj");
        let edges = plan(&src, &out, "arm64-ravynos", "RVVIRT", &BTreeMap::new()).expect("plan");
        assert!(edges.is_empty());
    }

    /// `bsd` and `iokit` write `CFLAGS+=` across backslash continuations
    /// (`bsd/conf/Makefile.template`), and the force-include sits on the
    /// second physical line: the reader joins them before splitting.
    #[test]
    fn a_continued_cflags_line_is_read_as_one() {
        let conf = crate::test_dir("compile-continued-cflags");
        std::fs::create_dir_all(&conf).unwrap();
        std::fs::write(
            conf.join("Makefile.template"),
            "CFLAGS+= -DBSD_BUILD -DKERNEL_PRIVATE \\\n\t-include meta_features.h \\\n\t-DMACH_KERNEL_PRIVATE\n",
        )
        .unwrap();
        let flags = template_flags(&conf).expect("flags");
        assert!(flags.contains(&String::from("-include")), "{flags:?}");
        assert!(
            flags.contains(&String::from("meta_features.h")),
            "{flags:?}"
        );
        assert!(flags.contains(&String::from("-DBSD_BUILD")), "{flags:?}");
        assert!(
            flags.contains(&String::from("-DMACH_KERNEL_PRIVATE")),
            "{flags:?}"
        );
    }

    /// `bsd`'s and `iokit`'s templates wrote the force-include in a form the
    /// reader did not accept, and the plan refused them outright; both now
    /// plan their `standard` sources.
    #[test]
    fn every_component_that_names_a_standard_source_plans_one() {
        let src = tree();
        for component in IMPORTED {
            let listed = sources(&src, component, "arm64-ravynos").expect(component);
            if component == &"san" {
                assert!(listed.is_empty(), "san names only optional entries");
                continue;
            }
            assert!(!listed.is_empty(), "{component} names no source");
            let flags = flags(
                &src,
                Path::new("/obj"),
                component,
                "arm64-ravynos",
                "RVVIRT",
            )
            .unwrap_or_else(|e| panic!("{component}: {e}"));
            assert!(
                flags.iter().any(|f| f == "meta_features.h"),
                "{component}: {:?}",
                flags
            );
        }
    }

    /// Apple's corecrypto is not open source, so no `osfmk/corecrypto` source
    /// reaches the kernel: ADR-12 replaces it with BoringSSL's `libcc_kext`.
    #[test]
    fn no_corecrypto_source_is_planned() {
        let src = tree();
        let listed = sources(&src, "osfmk", "arm64-ravynos").expect("osfmk");
        assert!(!listed.is_empty(), "osfmk names sources");
        for source in &listed {
            assert!(
                !source.to_string_lossy().contains("/osfmk/corecrypto/"),
                "{} is Apple's corecrypto",
                source.display()
            );
        }
    }

    /// `security` reaches `<bsd/bsm/audit.h>` through its own
    /// `INCFLAGS_MAKEFILE` line, expanded from `$(SOURCE)`.
    #[test]
    fn the_security_template_include_is_expanded() {
        let src = tree();
        let flags = flags(
            &src,
            Path::new("/obj"),
            "security",
            "arm64-ravynos",
            "RVVIRT",
        )
        .expect("security flags");
        let root = src.join("security").join("..");
        let expected = format!("-I{}", root.display());
        assert!(flags.iter().any(|f| f == &expected), "{flags:?}");
        assert!(!flags.iter().any(|f| f.contains("$(SOURCE)")), "{flags:?}");
    }
}
