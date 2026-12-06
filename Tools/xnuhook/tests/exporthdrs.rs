// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `--export` and the layout it builds: the hook's plan puts
//! `osfmk/libsa/string.h` at `<out>/EXPORT_HDRS/osfmk/string.h`, and
//! `clang` then answers `<string.h>` with that wrapper rather than the C
//! library's own header. The header does not compile without XNU's sysroot,
//! so what is proved here is resolution (`clang -H`), not a build.

use std::path::{Path, PathBuf};
use std::process::Command;

fn root() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR"))
        .parent()
        .and_then(Path::parent)
        .unwrap()
        .to_path_buf()
}

fn scratch(name: &str) -> PathBuf {
    let dir = Path::new(env!("CARGO_TARGET_TMPDIR")).join(format!("{name}-{}", std::process::id()));
    std::fs::create_dir_all(&dir).unwrap();
    dir
}

fn export() -> Command {
    let mut command = Command::new(env!("CARGO_BIN_EXE_xnuhook"));
    command.arg("--export");
    command
}

#[test]
fn export_copies_the_header_and_repeats_without_error() {
    let dir = scratch("export-copy");
    let from = root().join("Kernel/xnu/osfmk/libsa/string.h");
    let to = dir.join("EXPORT_HDRS/osfmk/string.h");
    std::fs::create_dir_all(to.parent().unwrap()).unwrap();
    for _ in 0..2 {
        let out = export().arg(&from).arg(&to).output().unwrap();
        assert!(
            out.status.success(),
            "{}",
            String::from_utf8_lossy(&out.stderr)
        );
        assert_eq!(std::fs::read(&to).unwrap(), std::fs::read(&from).unwrap());
    }
}

#[test]
fn export_fails_on_a_missing_header() {
    let dir = scratch("export-missing");
    let to = dir.join("out.h");
    std::fs::create_dir_all(&dir).unwrap();
    let out = export()
        .arg(dir.join("absent.h"))
        .arg(&to)
        .output()
        .unwrap();
    assert!(!out.status.success());
    let err = String::from_utf8_lossy(&out.stderr);
    assert!(err.contains("E-HOOK-EXPORT"), "{err}");
    assert!(!to.exists());
}

/// `<string.h>` resolves to the exported wrapper with the layout on the
/// include path and to the C library's header without it. Skipped, with a
/// note, on a host that has no clang.
#[test]
fn clang_resolves_string_h_through_the_exported_layout() {
    if Command::new("clang").arg("--version").output().is_err() {
        eprintln!("skipping: no clang on this host");
        return;
    }
    let dir = scratch("export-clang");
    let layout = dir.join("EXPORT_HDRS/osfmk");
    std::fs::create_dir_all(&layout).unwrap();
    let out = export()
        .arg(root().join("Kernel/xnu/osfmk/libsa/string.h"))
        .arg(layout.join("string.h"))
        .output()
        .unwrap();
    assert!(
        out.status.success(),
        "{}",
        String::from_utf8_lossy(&out.stderr)
    );

    let probe = dir.join("probe.c");
    std::fs::write(&probe, "#include <string.h>\n").unwrap();
    let first = |arguments: &[&str]| -> String {
        let out = Command::new("clang")
            .arg("-H")
            .arg("-fsyntax-only")
            .args(arguments)
            .arg(&probe)
            .output()
            .unwrap();
        String::from_utf8_lossy(&out.stderr)
            .lines()
            .find(|line| line.starts_with(". "))
            .unwrap_or_else(|| panic!("clang named no header for {arguments:?}"))
            .to_string()
    };

    let with = first(&["-I", layout.to_str().unwrap()]);
    assert_eq!(with, format!(". {}", layout.join("string.h").display()));
    let without = first(&[]);
    assert!(
        without.trim_end().ends_with("string.h") && without != with,
        "{without}"
    );
}

/// `<sys/cdefs.h>`, included by `osfmk/libsa/string.h:52`, resolves to
/// `bsd/sys/cdefs.h` through the layout and not at all without it. That is
/// the step `bsd/sys` is in `DIRS` for: before it, every osfmk source stopped
/// on `'sys/cdefs.h' file not found`. What the header then needs next is the
/// generated `sys/_symbol_aliasing.h`, which no step writes yet. Skipped,
/// with a note, on a host that has no clang.
#[test]
fn clang_resolves_sys_cdefs_h_through_the_layout() {
    if Command::new("clang").arg("--version").output().is_err() {
        eprintln!("skipping: no clang on this host");
        return;
    }
    let dir = scratch("export-sys");
    let out = dir.join("EXPORT_HDRS");
    let osfmk = out.join("osfmk");
    let sys = out.join("bsd/sys");
    std::fs::create_dir_all(&osfmk).unwrap();
    std::fs::create_dir_all(&sys).unwrap();
    for (from, to) in [
        ("osfmk/libsa/string.h", osfmk.join("string.h")),
        ("bsd/sys/cdefs.h", sys.join("cdefs.h")),
    ] {
        let run = export()
            .arg(root().join("Kernel/xnu").join(from))
            .arg(&to)
            .output()
            .unwrap();
        assert!(
            run.status.success(),
            "{}",
            String::from_utf8_lossy(&run.stderr)
        );
    }
    let probe = dir.join("probe.c");
    std::fs::write(&probe, "#include <string.h>\n").unwrap();
    let headers = |arguments: &[&str]| -> String {
        let run = Command::new("clang")
            .args(["-H", "-fsyntax-only", "-nostdlibinc"])
            .args(arguments)
            .arg(&probe)
            .output()
            .unwrap();
        String::from_utf8_lossy(&run.stderr).to_string()
    };

    let bsd = out.join("bsd");
    let with = headers(&["-I", osfmk.to_str().unwrap(), "-I", bsd.to_str().unwrap()]);
    let wanted = format!(". {}", sys.join("cdefs.h").display());
    assert!(
        with.lines()
            .any(|line| line.trim_start_matches('.') == &wanted[1..]),
        "clang did not name {wanted}: {with}"
    );
    let without = headers(&["-I", osfmk.to_str().unwrap()]);
    assert!(
        without.contains("'sys/cdefs.h' file not found"),
        "{without}"
    );
}

/// `<security/mac.h>`, included by `osfmk/kern/` sources, resolves to
/// `security/mac.h` through the layout, and not at all without it. That is the
/// step `security` is in `DIRS` for: its `Makefile` sets
/// `EXPORT_MI_DIR = security`, so the seven `PRIVATE_KERNELFILES` land under
/// `EXPORT_HDRS/security/security/`. Only the resolution is asserted here; the
/// header then wants the SDK's kernel headers (GAP-69). Skipped, with a note,
/// on a host that has no clang.
#[test]
fn clang_resolves_security_mac_h_through_the_layout() {
    if Command::new("clang").arg("--version").output().is_err() {
        eprintln!("skipping: no clang on this host");
        return;
    }
    let dir = scratch("export-security");
    let import = dir.join("EXPORT_HDRS/security");
    let layout = import.join("security");
    std::fs::create_dir_all(&layout).unwrap();
    let run = export()
        .arg(root().join("Kernel/xnu/security/mac.h"))
        .arg(layout.join("mac.h"))
        .output()
        .unwrap();
    assert!(
        run.status.success(),
        "{}",
        String::from_utf8_lossy(&run.stderr)
    );
    let probe = dir.join("probe.c");
    std::fs::write(&probe, "#include <security/mac.h>\n").unwrap();
    let headers = |arguments: &[&str]| -> String {
        let run = Command::new("clang")
            .args(["-H", "-fsyntax-only", "-nostdlibinc"])
            .args(arguments)
            .arg(&probe)
            .output()
            .unwrap();
        String::from_utf8_lossy(&run.stderr).to_string()
    };

    let with = headers(&["-I", import.to_str().unwrap()]);
    let wanted = format!(". {}", layout.join("mac.h").display());
    assert!(
        with.lines().any(|line| line == wanted),
        "clang did not name {wanted}: {with}"
    );
    let without = headers(&[]);
    assert!(
        without.contains("'security/mac.h' file not found"),
        "{without}"
    );
}

/// `<stdlib.h>` resolves to the kernel's `osfmk/libsa/stdlib.h` through the
/// layout under XNU's own `-nostdlibinc`, and not at all without it: byacc's
/// skeleton includes the header for the `malloc`, `realloc` and `free` it
/// calls. Skipped, with a note, on a host that has no clang.
#[test]
fn clang_resolves_stdlib_h_under_nostdlibinc() {
    if Command::new("clang").arg("--version").output().is_err() {
        eprintln!("skipping: no clang on this host");
        return;
    }
    let dir = scratch("export-stdlib");
    let layout = dir.join("EXPORT_HDRS/osfmk");
    std::fs::create_dir_all(&layout).unwrap();
    let out = export()
        .arg(root().join("Kernel/xnu/osfmk/libsa/stdlib.h"))
        .arg(layout.join("stdlib.h"))
        .output()
        .unwrap();
    assert!(
        out.status.success(),
        "{}",
        String::from_utf8_lossy(&out.stderr)
    );
    let probe = dir.join("probe.c");
    std::fs::write(&probe, "#include <stdlib.h>\n").unwrap();

    let with = Command::new("clang")
        .args(["-H", "-fsyntax-only", "-nostdlibinc", "-I"])
        .arg(&layout)
        .arg(&probe)
        .output()
        .unwrap();
    let headers = String::from_utf8_lossy(&with.stderr);
    let wanted = format!(". {}", layout.join("stdlib.h").display());
    assert!(
        headers.lines().any(|line| line == wanted),
        "clang did not name {wanted}: {headers}"
    );

    let without = Command::new("clang")
        .args(["-fsyntax-only", "-nostdlibinc"])
        .arg(&probe)
        .output()
        .unwrap();
    let err = String::from_utf8_lossy(&without.stderr);
    assert!(err.contains("'stdlib.h' file not found"), "{err}");
}
