// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `assym.s`, the offsets the x86_64 assembly includes (WP1.5).
//! `osfmk/conf/Makefile.template:493-514` compiles `<machine>/genassym.c` to
//! text and rewrites every `DEFINITION__define__` line into a `#define` pair
//! with two `sed` passes. `sed` is a GNU tool this tree does not run, so the
//! same rewrite is done here in Rust. The compile is a `compile` edge like any
//! other source (`emit = "assembly"`), not an argv of this hook's own: the
//! target's flag table — `--target`, `-isysroot`, `-fblocks` — is appended to
//! a compile edge by `rv`, and a `cc` line written here would be missing it.

use crate::compile;
use crate::Compile;
use crate::Generate;

use std::path::{Path, PathBuf};

/// The compile edge that writes `<out>/obj/src/<machine>/genassym.c.s`, and the
/// edge that runs `--assym` over it to write `<out>/assym.s`. `None` when the
/// tree has no offsets source.
pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    flags: &[String],
    hook: &Path,
) -> Result<Option<(Compile, Generate)>, String> {
    let machine = compile::machine(target);
    // The offsets source sits in the machine directory, except x86_64, whose
    // it keeps in `i386/`; whichever exists is the one compiled.
    let source = [machine, "i386", "arm64"]
        .iter()
        .map(|dir| src.join("osfmk").join(dir).join("genassym.c"))
        .find(|path| path.is_file());
    let Some(source) = source else {
        return Ok(None);
    };
    let rel = source.strip_prefix(src).map_err(|_| {
        format!(
            "E-HOOK-ASSYM: {} is not under {}",
            source.display(),
            src.display()
        )
    })?;
    let mut object = out.join("obj").join("src").join(rel).into_os_string();
    object.push(".s");
    let object = PathBuf::from(object);
    let assym = out.join("assym.s");

    let edge = Compile {
        flags: flags.to_vec(),
        lang: String::from("c"),
        emit: Some(String::from("assembly")),
        source,
    };
    let rewrite = Generate {
        argv: vec![
            hook.display().to_string(),
            String::from("--assym"),
            object.display().to_string(),
            assym.display().to_string(),
        ],
        inputs: vec![object],
        outputs: vec![assym],
    };
    Ok(Some((edge, rewrite)))
}

/// The two `sed` expressions of `Makefile.template:512`, applied in order: a
/// `DEFINITION__define__NAME: ... .ascii "VALUE"` pair becomes
/// `#define NAME VALUE` followed by `#define NAME_NUM VALUE`, which is what
/// the assembly reads.
pub fn rewrite(text: &str) -> String {
    const MARKER: &str = "DEFINITION__define__";
    let mut out = String::new();
    for line in text.lines() {
        let Some(pos) = line.find(MARKER) else {
            continue;
        };
        let rest = &line[pos + MARKER.len()..];
        let Some((name, tail)) = rest.split_once(':') else {
            continue;
        };
        let name = name.trim();
        let Some(value) = last_number(tail) else {
            continue;
        };
        if name.is_empty() {
            continue;
        }
        out.push_str(&format!("#define {name} {value}\n"));
        out.push_str(&format!("#define {name}_NUM {value}\n"));
    }
    out
}

/// The offset is the last number on the line: the assembler writes it as
/// `.ascii "DEFINITION__define__NAME: .ascii \"VALUE\""`, so the value follows
/// the last escaped quote rather than sitting between two plain ones.
fn last_number(text: &str) -> Option<&str> {
    let mut best: Option<&str> = None;
    let mut start = None;
    for (i, c) in text.char_indices() {
        if c.is_ascii_digit() {
            start.get_or_insert(i);
        } else if let Some(from) = start.take() {
            best = Some(&text[from..i]);
        }
    }
    if let Some(from) = start {
        best = Some(&text[from..]);
    }
    best
}

/// `xnuhook --assym <genassym.o> <assym.s>`: the generate step that follows
/// the compile.
pub fn generate(from: &Path, to: &Path) -> Result<(), String> {
    let text = std::fs::read_to_string(from)
        .map_err(|e| format!("E-HOOK-ASSYM: {}: {e}", from.display()))?;
    let written = rewrite(&text);
    if written.is_empty() {
        return Err(format!("E-HOOK-ASSYM: {} names no offset", from.display()));
    }
    if let Some(parent) = to.parent() {
        std::fs::create_dir_all(parent)
            .map_err(|e| format!("E-HOOK-ASSYM: {}: {e}", parent.display()))?;
    }
    std::fs::write(to, written).map_err(|e| format!("E-HOOK-ASSYM: {}: {e}", to.display()))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The shape `clang -S` emits for `genassym.c`'s `DEFINITION__define__`
    /// lines: the name, a colon, then `.ascii "<offset>"`.
    const OBJECT: &str = "\
\t.section\t__TEXT,__text,regular,pure_instructions
_foo:
\t.ascii\t\"DEFINITION__define__THREAD_SELF: .ascii \\\"72\\\"\"
\t.ascii\t\"DEFINITION__define__IKM_HDR_SIZE: .ascii \\\"16\\\"\"
\t.ascii\t\"something else\"
";

    #[test]
    fn a_definition_becomes_two_defines() {
        let rewritten = rewrite(OBJECT);
        assert!(
            rewritten.contains("#define THREAD_SELF 72\n"),
            "{rewritten}"
        );
        assert!(
            rewritten.contains("#define THREAD_SELF_NUM 72\n"),
            "{rewritten}"
        );
        assert!(
            rewritten.contains("#define IKM_HDR_SIZE 16\n"),
            "{rewritten}"
        );
    }

    #[test]
    fn a_line_that_is_not_a_definition_is_dropped() {
        let rewritten = rewrite(OBJECT);
        assert!(!rewritten.contains("something else"), "{rewritten}");
        assert_eq!(rewritten.lines().count(), 4, "{rewritten}");
    }

    #[test]
    fn the_last_number_is_the_offset() {
        assert_eq!(last_number(" .ascii \\\"72\\\"\""), Some("72"));
        assert_eq!(last_number(" .ascii \"DEFINITION__define__X\""), None);
    }

    #[test]
    fn generate_writes_the_header() {
        let dir = std::env::temp_dir().join(format!("assym-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let object = dir.join("genassym.o");
        let header = dir.join("assym.s");
        std::fs::write(&object, OBJECT).unwrap();
        generate(&object, &header).unwrap();
        let written = std::fs::read_to_string(&header).unwrap();
        assert!(written.contains("#define THREAD_SELF 72"), "{written}");
        std::fs::remove_file(&object).ok();
        std::fs::remove_file(&header).ok();
        std::fs::remove_dir(&dir).ok();
    }
}
