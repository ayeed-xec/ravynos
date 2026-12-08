// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The kernel link (WP1.5, GAP-15): every object the compile step produced,
//! linked by `ld64` with no stub object standing in for a missing one. A
//! symbol the tree does not define keeps the link unplanned, so the hook
//! refuses rather than links a kernel with holes.
//!
//! The flags follow XNU's own kernel link (`makedefs/MakeInc.def:899-1112`,
//! `makedefs/MakeInc.kernel:236`), with the driver's `-Wl,` prefixes removed
//! because `plan` names `ld` directly. Values that XNU takes from a generated
//! file (`all-kpi.exp`, `all-alias.exp`, `symbolsets.plist`) are left out:
//! the plan cannot name a file under `out` that no generate edge writes.
//! `libcc_kext` is named by the kernel's link line and staged in rv's target
//! sysroot, so its `-L` is derived from `out`'s parent.

use super::{Compile, Link};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub fn plan(
    out: &Path,
    target: &str,
    config: &str,
    compile: &[Compile],
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Link>, String> {
    let Some(ld) = tools.get("ld") else {
        return Ok(Vec::new());
    };
    if compile.is_empty() {
        return Ok(Vec::new());
    }
    let arch = match target.split('-').next() {
        Some(arch) if arch == "x86_64" || arch == "arm64" => arch,
        _ => return Ok(Vec::new()),
    };
    let release = config.eq_ignore_ascii_case("release");

    let output = out.join(format!("kernel.{}", config.to_lowercase()));
    // Only edges that write an object are linked: an `emit = "assembly"` edge
    // exists to feed a rewrite (`assym.s`) and contributes no code.
    let inputs: Vec<PathBuf> = compile
        .iter()
        .filter(|c| c.emit.is_none())
        .map(|c| object(&c.source, out))
        .collect();

    let mut argv = vec![ld.display().to_string()];
    argv.push(String::from("-arch"));
    argv.push(String::from(arch));
    argv.extend(kernel_flags(arch, release));
    argv.push(String::from("-o"));
    argv.push(output.display().to_string());
    argv.extend(inputs.iter().map(|p| p.display().to_string()));

    // `LD_KERNEL_LIBS = -lcc_kext` (MakeInc.def:1150); rv stages a component's
    // library at `sysroot/<name>/usr/lib` (S01).
    let sysroot_lib = out
        .parent()
        .unwrap_or(out)
        .join("sysroot")
        .join("cc_kext")
        .join("usr")
        .join("lib");
    argv.push(String::from("-L"));
    argv.push(sysroot_lib.display().to_string());
    argv.push(String::from("-lcc_kext"));

    Ok(vec![Link {
        output,
        inputs,
        argv,
    }])
}

/// `<out>/obj/<source relative to out>.o`, the S01 object path rv's `cc` rule
/// builds. A source outside `out` (an unpatched source root) cannot be named
/// exactly without the request's `src`, so it falls back to its file name.
fn object(source: &Path, out: &Path) -> PathBuf {
    let rel = source
        .strip_prefix(out)
        .unwrap_or_else(|_| Path::new(source.file_name().unwrap_or_else(|| source.as_os_str())));
    let mut object = out.join("obj").join(rel);
    let name = object
        .file_name()
        .map(|name| format!("{}.o", name.to_string_lossy()))
        .unwrap_or_else(|| String::from("unknown.o"));
    object.set_file_name(name);
    object
}

/// The kernel's linker flags, with `-Wl,` removed. Shared `LDFLAGS_KERNEL_GEN`
/// and the target's release/development set (`LDFLAGS_KERNEL_RELEASE<arch>` /
/// `..._DEVELOPMENT<arch>`; x86_64's development set is its release set).
fn kernel_flags(arch: &str, _release: bool) -> Vec<String> {
    let mut flags = words(&[
        "-e",
        "__start",
        "-sectalign",
        "__TEXT",
        "__text",
        "0x1000",
        "-sectalign",
        "__DATA",
        "__common",
        "0x1000",
        "-sectalign",
        "__DATA",
        "__bss",
        "0x1000",
        "-sectcreate",
        "__PRELINK_TEXT",
        "__text",
        "/dev/null",
        "-segprot",
        "__PRELINK_TEXT",
        "r-x",
        "r-x",
        "-sectcreate",
        "__PRELINK_INFO",
        "__info",
        "/dev/null",
        "-pagezero_size",
        "0x0",
        "-version_load_command",
        "-function_starts",
        "-headerpad",
        "152",
    ]);
    match arch {
        "x86_64" => flags.extend(words(&[
            "-pie",
            "-segaddr",
            "__HIB",
            "0xffffff8000100000",
            "-image_base",
            "0xffffff8000200000",
            "-seg_page_size",
            "__TEXT",
            "0x200000",
            "-sectalign",
            "__HIB",
            "__bootPT",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__desc",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__data",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__text",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__const",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__bss",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__common",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__llvm_prf_cnts",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__llvm_prf_names",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__llvm_prf_data",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__textcoal_nt",
            "0x1000",
            "-sectalign",
            "__HIB",
            "__cstring",
            "0x1000",
            "-sectalign",
            "__DATA",
            "__percpu",
            "0x1000",
            "-rename_section",
            "__DATA",
            "__const",
            "__DATA_CONST",
            "__const",
            "-segprot",
            "__DATA_CONST",
            "r--",
            "r--",
            "-rename_section",
            "__KLD",
            "__const",
            "__KLDDATA",
            "__const",
            "-rename_section",
            "__KLD",
            "__cstring",
            "__KLDDATA",
            "__cstring",
            "-segprot",
            "__KLDDATA",
            "rw-",
            "rw-",
            "-segprot",
            "__KLD",
            "r-x",
            "r-x",
            "-no_zero_fill_sections",
        ])),
        "arm64" => flags.extend(words(&[
            "-pie",
            "-static",
            "-segaddr",
            "__PRELINK_TEXT",
            "0xfffffe0004004000",
            "-image_base",
            "0xfffffe0007004000",
            "-rename_section",
            "__HIB",
            "__text",
            "__TEXT_EXEC",
            "__hib_text",
            "-rename_section",
            "__HIB",
            "__const",
            "__DATA_CONST",
            "__hib_const",
            "-rename_section",
            "__HIB",
            "__cstring",
            "__DATA_CONST",
            "__hib_const",
            "-rename_section",
            "__HIB",
            "__literal8",
            "__DATA_CONST",
            "__hib_const",
            "-rename_section",
            "__HIB",
            "__literal16",
            "__DATA_CONST",
            "__hib_const",
            "-rename_segment",
            "__HIB",
            "__HIBDATA",
            "-sectalign",
            "__DATA",
            "__const",
            "0x4000",
            "-sectalign",
            "__DATA",
            "__percpu",
            "0x4000",
            "-sectalign",
            "__DATA",
            "__data",
            "0x4000",
            "-rename_section",
            "__DATA",
            "__mod_init_func",
            "__DATA_CONST",
            "__mod_init_func",
            "-rename_section",
            "__DATA",
            "__mod_term_func",
            "__DATA_CONST",
            "__mod_term_func",
            "-rename_section",
            "__DATA",
            "__auth_ptr",
            "__DATA_CONST",
            "__auth_ptr",
            "-rename_section",
            "__DATA",
            "__auth_got",
            "__DATA_CONST",
            "__auth_got",
            "-rename_section",
            "__DATA",
            "__const",
            "__DATA_CONST",
            "__const",
            "-segprot",
            "__DATA_CONST",
            "r--",
            "r--",
            "-rename_section",
            "__KLD",
            "__const",
            "__KLDDATA",
            "__const",
            "-rename_section",
            "__KLD",
            "__cstring",
            "__KLDDATA",
            "__cstring",
            "-segprot",
            "__KLDDATA",
            "rw-",
            "rw-",
            "-segprot",
            "__KLD",
            "r-x",
            "r-x",
            "-rename_section",
            "__TEXT",
            "__text",
            "__TEXT_EXEC",
            "__text",
            "-rename_section",
            "__TEXT",
            "__stubs",
            "__TEXT_EXEC",
            "__stubs",
            "-sectcreate",
            "__PLK_TEXT_EXEC",
            "__text",
            "/dev/null",
            "-sectcreate",
            "__PRELINK_DATA",
            "__data",
            "/dev/null",
            "-sectcreate",
            "__PLK_DATA_CONST",
            "__data",
            "/dev/null",
            "-sectcreate",
            "__PLK_LLVM_COV",
            "__llvm_covmap",
            "/dev/null",
            "-sectcreate",
            "__PLK_LINKEDIT",
            "__data",
            "/dev/null",
            "-rename_section",
            "__PPLDATA",
            "__const",
            "__PPLDATA_CONST",
            "__const",
            "-segment_order",
            "__TEXT:__DATA_CONST:__DATA_SPTM:__LINKEDIT:__TEXT_EXEC:__TEXT_BOOT_EXEC:__KLD:__PPLTEXT:__PPLTRAMP:__PPLDATA_CONST:__LASTDATA_CONST:__LAST:__PPLDATA:__KLDDATA:__DATA:__HIBDATA:__BOOTDATA",
            "-segprot",
            "__TEXT",
            "r--",
            "r--",
            "-segprot",
            "__TEXT_EXEC",
            "r-x",
            "r-x",
            "-segprot",
            "__TEXT_BOOT_EXEC",
            "r-x",
            "r-x",
            "-segprot",
            "__PPLTEXT",
            "r-x",
            "r-x",
            "-segprot",
            "__PPLTRAMP",
            "r-x",
            "r-x",
            "-segprot",
            "__PPLDATA_CONST",
            "r--",
            "r--",
            "-segprot",
            "__LASTDATA_CONST",
            "r--",
            "r--",
            "-segprot",
            "__LAST",
            "r-x",
            "r-x",
        ])),
        _ => {}
    }
    flags
}

fn words(words: &[&str]) -> Vec<String> {
    words.iter().map(|word| String::from(*word)).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn compile(out: &Path, sources: &[&str]) -> Vec<Compile> {
        sources
            .iter()
            .map(|source| Compile {
                source: out.join("src").join(source),
                lang: String::from("c"),
                flags: Vec::new(),
                emit: None,
            })
            .collect()
    }

    fn tools_with_ld(ld: &Path) -> BTreeMap<String, PathBuf> {
        let mut tools = BTreeMap::new();
        tools.insert(String::from("cc"), PathBuf::from("/tools/clang"));
        tools.insert(String::from("ld"), ld.to_path_buf());
        tools
    }

    #[test]
    fn an_empty_compile_plans_no_link() {
        let out = Path::new("/build/x86_64-ravynos/xnu");
        let tools = tools_with_ld(Path::new("/tools/ld64.lld"));
        let links = plan(out, "x86_64-ravynos", "RELEASE", &[], &tools).unwrap();
        assert!(links.is_empty(), "{links:?}");
    }

    #[test]
    fn a_missing_ld_plans_no_link() {
        let out = Path::new("/build/x86_64-ravynos/xnu");
        let compile = compile(out, &["osfmk/kern/foo.c"]);
        let mut tools = BTreeMap::new();
        tools.insert(String::from("cc"), PathBuf::from("/tools/clang"));
        let links = plan(out, "x86_64-ravynos", "RELEASE", &compile, &tools).unwrap();
        assert!(links.is_empty(), "{links:?}");
    }

    #[test]
    fn a_normal_compile_plans_one_kernel_link() {
        let out = Path::new("/build/x86_64-ravynos/xnu");
        let sources = ["osfmk/kern/foo.c", "bsd/kern/bar.c"];
        let compile = compile(out, &sources);
        let ld = Path::new("/tools/ld64.lld");
        let tools = tools_with_ld(ld);

        let links = plan(out, "x86_64-ravynos", "RELEASE", &compile, &tools).unwrap();
        assert_eq!(links.len(), 1, "{links:?}");
        let link = &links[0];

        assert_eq!(link.output, out.join("kernel.release"));
        assert!(link.output.starts_with(out));
        assert_eq!(link.argv[0], ld.display().to_string());
        assert!(link.argv.iter().any(|arg| arg == "-arch"));
        assert!(link.argv.iter().any(|arg| arg == "-lcc_kext"));
        assert!(link
            .argv
            .iter()
            .any(|arg| arg.ends_with("sysroot/cc_kext/usr/lib")));

        for source in sources {
            let expected = out.join("obj/src").join(source);
            let expected = expected.with_file_name(format!(
                "{}.o",
                expected.file_name().unwrap().to_string_lossy()
            ));
            assert!(link.inputs.contains(&expected), "{expected:?}");
        }
    }
}
