// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The system-call generator (GAP-41): `bsd/kern/makesyscalls.sh`, run over
//! `bsd/kern/syscalls.master` as `makedefs/MakeInc.rule:553` and
//! `bsd/sys/Makefile:340` do it, which writes `sysproto.h` and `syscall.h` —
//! the two names `bsd/sys/Makefile:292` puts in `EXPORT_MI_GEN_LIST`, so
//! `<sys/sysproto.h>` and `<sys/syscall.h>` reach the kernel through the
//! export layout.
//!
//! The master is first run through `unifdef` with no defines, exactly as the
//! make rule does (`SEED_DEFINES` is never assigned in this tree), so the
//! `#if` blocks a RELEASE kernel does not build are dropped before the script
//! reads it.
//!
//! The script is the tree's own, left unmodified: it writes its outputs into
//! the current directory, so it is run with `<out>/bsd` as its working
//! directory and the two headers are copied on into `EXPORT_HDRS/bsd/sys`.

use super::Generate;
use std::fs;
use std::path::Path;
use std::process::Command;

/// The two files `bsd/sys/Makefile:292` lists as generated exports.
const HEADERS: [&str; 2] = ["sysproto.h", "syscall.h"];

pub fn plan(src: &Path, out: &Path, hook: &Path, unifdef: &Path) -> Result<Vec<Generate>, String> {
    let dir = out.join("bsd");
    let exported = out.join("EXPORT_HDRS/bsd/sys");
    let mut outputs = vec![dir.join("bsd.syscalls.master")];
    outputs.extend(HEADERS.iter().map(|name| dir.join(name)));
    outputs.extend(HEADERS.iter().map(|name| exported.join(name)));
    Ok(vec![Generate {
        outputs,
        inputs: vec![
            src.join("bsd/kern/syscalls.master"),
            src.join("bsd/kern/makesyscalls.sh"),
            unifdef.to_path_buf(),
        ],
        argv: vec![
            hook.display().to_string(),
            String::from("--syscalls"),
            src.display().to_string(),
            out.display().to_string(),
            unifdef.display().to_string(),
        ],
    }])
}

pub fn generate(src: &Path, out: &Path, unifdef: &Path) -> Result<(), String> {
    let master = src.join("bsd/kern/syscalls.master");
    let script = src.join("bsd/kern/makesyscalls.sh");
    let dir = out.join("bsd");
    let exported = out.join("EXPORT_HDRS/bsd/sys");
    for path in [&dir, &exported] {
        fs::create_dir_all(path).map_err(|e| format!("E-SYSCALLS-DIR: {}: {e}", path.display()))?;
    }

    let preprocessed = Command::new(unifdef)
        .arg(&master)
        .output()
        .map_err(|e| format!("E-SYSCALLS-UNIFDEF: {}: {e}", unifdef.display()))?;
    match preprocessed.status.code() {
        // `MakeInc.rule:556` treats unifdef's 2 as a parse failure of the
        // master, which is `syscalls.master`'s own syntax error.
        Some(0) => {}
        Some(2) => {
            return Err(format!(
                "E-SYSCALLS-MASTER: unifdef reports a parse failure in {}",
                master.display()
            ))
        }
        _ => {
            return Err(format!(
                "E-SYSCALLS-UNIFDEF: {} failed: {}",
                unifdef.display(),
                String::from_utf8_lossy(&preprocessed.stderr).trim()
            ))
        }
    }
    let list = dir.join("bsd.syscalls.master");
    fs::write(&list, &preprocessed.stdout)
        .map_err(|e| format!("E-SYSCALLS-WRITE: {}: {e}", list.display()))?;

    // The script writes `sysproto.h` and `syscall.h` into its working
    // directory, which is why it runs inside `<out>/bsd`.
    for mode in ["proto", "header"] {
        let run = Command::new("sh")
            .arg(&script)
            .arg(&list)
            .arg(mode)
            .current_dir(&dir)
            .output()
            .map_err(|e| format!("E-SYSCALLS-RUN: {} {mode}: {e}", script.display()))?;
        if !run.status.success() {
            return Err(format!(
                "E-SYSCALLS-RUN: {} {mode} failed: {}",
                script.display(),
                String::from_utf8_lossy(&run.stderr).trim()
            ));
        }
    }

    for name in HEADERS {
        let from = dir.join(name);
        fs::copy(&from, exported.join(name))
            .map_err(|e| format!("E-SYSCALLS-COPY: {}: {e}", from.display()))?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;

    fn root() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../..")
    }

    fn scratch(name: &str) -> PathBuf {
        super::super::test_dir(name)
    }

    fn unifdef() -> Option<PathBuf> {
        if let Some(path) = std::env::var_os("UNIFDEF") {
            return Some(PathBuf::from(path));
        }
        let path = std::env::var_os("PATH")?;
        std::env::split_paths(&path)
            .map(|dir| dir.join("unifdef"))
            .find(|path| path.is_file())
    }

    #[test]
    fn plan_names_the_generated_headers_and_their_exports() {
        let edges = plan(
            Path::new("/s"),
            Path::new("/o"),
            Path::new("/h/xnuhook"),
            Path::new("/t/unifdef"),
        )
        .unwrap();
        assert_eq!(edges.len(), 1);
        let edge = &edges[0];
        assert_eq!(edge.inputs[0], PathBuf::from("/s/bsd/kern/syscalls.master"));
        assert_eq!(edge.inputs[1], PathBuf::from("/s/bsd/kern/makesyscalls.sh"));
        for name in ["sysproto.h", "syscall.h"] {
            let generated = PathBuf::from(format!("/o/bsd/{name}"));
            let exported = PathBuf::from(format!("/o/EXPORT_HDRS/bsd/sys/{name}"));
            assert!(edge.outputs.contains(&generated), "{generated:?}");
            assert!(edge.outputs.contains(&exported), "{exported:?}");
        }
        assert_eq!(
            edge.argv,
            ["/h/xnuhook", "--syscalls", "/s", "/o", "/t/unifdef"]
        );
    }

    #[test]
    fn generate_writes_sysproto_and_syscall_from_the_master() {
        let unifdef = match unifdef() {
            Some(path) => path,
            None => {
                eprintln!("skipping: no unifdef on this host");
                return;
            }
        };
        let dir = scratch("syscalls-generate");
        let src = root().join("Kernel/xnu");
        generate(&src, &dir, &unifdef).expect("generate");

        let proto = fs::read_to_string(dir.join("EXPORT_HDRS/bsd/sys/sysproto.h")).unwrap();
        let header = fs::read_to_string(dir.join("EXPORT_HDRS/bsd/sys/syscall.h")).unwrap();
        // `syscalls.master` opens the table with SYS_exit, and sysproto.h
        // carries one `_args` struct per entry.
        assert!(header.contains("SYS_exit"), "syscall.h");
        assert!(proto.contains("struct exit_args {"), "sysproto.h");
        assert!(proto.contains("_SYS_SYSPROTO_H_"));
        assert!(
            fs::read_to_string(dir.join("bsd/bsd.syscalls.master"))
                .unwrap()
                .contains("1\tAUE_EXIT\tALL"),
            "the preprocessed master keeps the syscall table"
        );
    }
}
