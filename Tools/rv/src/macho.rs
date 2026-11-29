// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The S02 Mach-O assertion, run by `rv build` after every Darwin-target link:
//! the output is a 64-bit Mach-O of the target's CPU and the file type its kind
//! links to, and carries `LC_BUILD_VERSION` with platform 1 (macOS, ADR-02) and
//! the deployment version as minos (ADR-01). Kernel and kext outputs are held
//! to the magic, CPU and file type only. Anything else is `E-FORMAT`.

use crate::flags::DEPLOYMENT;
use std::io::Read;
use std::path::Path;
use std::process::Command;

pub struct Expect {
    /// llvm-objdump's spelling: `X86_64`, `ARM64`.
    pub cpu: &'static str,
    /// llvm-objdump's spelling, without `MH_`: `DYLIB`, `EXECUTE`, ...
    pub filetype: &'static str,
    /// Whether `LC_BUILD_VERSION` is required.
    pub build_version: bool,
}

/// The file type a link of `kind` produces (ADR-04, the flag table's link
/// commands), or None for a kind that is not a Mach-O link.
pub fn filetype(kind: &str) -> Option<&'static str> {
    Some(match kind {
        "dylib" | "framework" => "DYLIB",
        "executable" | "app" | "test-kernel" => "EXECUTE",
        "bundle" | "plugin" | "xpc-service" | "dext" => "BUNDLE",
        "kext" => "KEXT_BUNDLE",
        _ => return None,
    })
}

pub fn cpu(arch: &str) -> Option<&'static str> {
    match arch {
        "x86_64" => Some("X86_64"),
        "arm64" => Some("ARM64"),
        _ => None,
    }
}

pub fn check(path: &Path, expect: &Expect) -> Result<(), String> {
    let fail = |why: String| format!("error: E-FORMAT: {}: {why}", path.display());
    let mut magic = [0u8; 4];
    std::fs::File::open(path)
        .and_then(|mut f| f.read_exact(&mut magic))
        .map_err(|e| fail(format!("cannot read the header: {e}")))?;
    // For a universal file llvm-objdump prints the headers of the slice for
    // the host's architecture, so its text would pass a fat file holding a
    // right slice; the magic tells.
    match &magic {
        b"\x7fELF" => return Err(fail(String::from("is ELF, not Mach-O"))),
        [b'M', b'Z', ..] => return Err(fail(String::from("is PE, not Mach-O"))),
        [0xca, 0xfe, 0xba, 0xbe | 0xbf] | [0xbe | 0xbf, 0xba, 0xfe, 0xca] => {
            return Err(fail(String::from(
                "is a universal (fat) file, expected MH_MAGIC_64",
            )))
        }
        _ => {}
    }
    let out = Command::new("llvm-objdump")
        .args(["--macho", "--private-headers"])
        .arg(path)
        .output()
        .map_err(|e| fail(format!("cannot run llvm-objdump: {e}")))?;
    // llvm-objdump exits 0 for a file that is not Mach-O, so the verdict comes
    // from what it printed.
    let mut text = String::from_utf8_lossy(&out.stdout).into_owned();
    text.push_str(&String::from_utf8_lossy(&out.stderr));
    judge(&text, expect).map_err(fail)
}

fn judge(headers: &str, expect: &Expect) -> Result<(), String> {
    let mut lines = headers.lines();
    if !lines.any(|l| l == "Mach header") {
        let said = headers.lines().last().unwrap_or_default();
        return Err(format!("not a Mach-O file: {said}"));
    }
    // The row under the column names: magic cputype cpusubtype caps filetype ...
    let row: Vec<&str> = lines
        .nth(1)
        .unwrap_or_default()
        .split_whitespace()
        .collect();
    let field = |i: usize| row.get(i).copied().unwrap_or("none");
    if field(0) != "MH_MAGIC_64" {
        return Err(format!("magic is {}, expected MH_MAGIC_64", field(0)));
    }
    if field(1) != expect.cpu {
        return Err(format!("cputype is {}, expected {}", field(1), expect.cpu));
    }
    if field(4) != expect.filetype {
        return Err(format!(
            "filetype is MH_{}, expected MH_{}",
            field(4),
            expect.filetype
        ));
    }
    if !expect.build_version {
        return Ok(());
    }
    let command: Vec<&str> = headers
        .lines()
        .skip_while(|l| l.trim() != "cmd LC_BUILD_VERSION")
        .take_while(|l| !l.starts_with("Load command"))
        .collect();
    if command.is_empty() {
        return Err(String::from("no LC_BUILD_VERSION"));
    }
    let value = |key: &str| {
        command
            .iter()
            .find_map(|l| l.trim().strip_prefix(key)?.strip_prefix(' ').map(str::trim))
            .unwrap_or("none")
    };
    if value("platform") != "macos" {
        return Err(format!(
            "LC_BUILD_VERSION platform is {}, expected macos",
            value("platform")
        ));
    }
    if value("minos") != DEPLOYMENT {
        return Err(format!(
            "LC_BUILD_VERSION minos is {}, expected {DEPLOYMENT}",
            value("minos")
        ));
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    /// What llvm-objdump 18 prints for an x86_64 dylib ld64.lld linked with
    /// `-platform_version macos 27.2 27.2`, trimmed to the parts judged.
    const DYLIB: &str = "libh.dylib:
Mach header
      magic cputype cpusubtype  caps    filetype ncmds sizeofcmds      flags
MH_MAGIC_64  X86_64        ALL  0x00       DYLIB    10        512   NOUNDEFS DYLDLINK TWOLEVEL
Load command 0
      cmd LC_SEGMENT_64
  cmdsize 152
Load command 9
       cmd LC_BUILD_VERSION
   cmdsize 32
  platform macos
       sdk 27.2
     minos 27.2
    ntools 1
      tool lld
";

    const X86_DYLIB: Expect = Expect {
        cpu: "X86_64",
        filetype: "DYLIB",
        build_version: true,
    };

    #[test]
    fn a_dylib_for_the_target_passes() {
        assert_eq!(judge(DYLIB, &X86_DYLIB), Ok(()));
    }

    #[test]
    fn the_wrong_cpu_or_file_type_is_refused() {
        let arm = Expect {
            cpu: "ARM64",
            ..X86_DYLIB
        };
        assert!(judge(DYLIB, &arm)
            .unwrap_err()
            .contains("cputype is X86_64"));
        let exe = Expect {
            filetype: "EXECUTE",
            ..X86_DYLIB
        };
        assert!(judge(DYLIB, &exe)
            .unwrap_err()
            .contains("MH_DYLIB, expected MH_EXECUTE"));
    }

    #[test]
    fn an_old_minos_or_another_platform_is_refused() {
        let old = DYLIB.replace("minos 27.2", "minos 11.0");
        assert!(judge(&old, &X86_DYLIB)
            .unwrap_err()
            .contains("minos is 11.0"));
        let ios = DYLIB.replace("platform macos", "platform ios");
        assert!(judge(&ios, &X86_DYLIB)
            .unwrap_err()
            .contains("platform is ios"));
        let none = DYLIB.replace("LC_BUILD_VERSION", "LC_VERSION_MIN_MACOSX");
        assert!(judge(&none, &X86_DYLIB)
            .unwrap_err()
            .contains("no LC_BUILD_VERSION"));
    }

    /// Kernel and kext outputs are held to magic and file type only (S02).
    #[test]
    fn a_kernel_output_needs_no_build_version() {
        let kernel = DYLIB
            .replace("DYLIB    10", "EXECUTE    10")
            .replace("LC_BUILD_VERSION", "LC_UUID");
        let expect = Expect {
            filetype: "EXECUTE",
            build_version: false,
            ..X86_DYLIB
        };
        assert_eq!(judge(&kernel, &expect), Ok(()));
    }

    #[test]
    fn objdump_text_for_a_non_macho_file_is_refused() {
        let text = "llvm-objdump: error: 'e.o': object is not a Mach-O file type.\n";
        assert!(judge(text, &X86_DYLIB)
            .unwrap_err()
            .contains("not a Mach-O file"));
    }

    #[test]
    fn an_elf_file_is_refused_before_objdump_runs() {
        let path = std::env::temp_dir().join(format!("rv-macho-elf-{}", std::process::id()));
        std::fs::write(&path, b"\x7fELF\x02\x01\x01\0").unwrap();
        let err = check(&path, &X86_DYLIB).unwrap_err();
        assert!(err.contains("E-FORMAT") && err.contains("is ELF"), "{err}");
        std::fs::remove_file(&path).ok();
    }

    /// S02 asks for MH_MAGIC_64; a universal file is refused in either byte
    /// order.
    #[test]
    fn a_universal_file_is_refused_by_its_magic() {
        let path = std::env::temp_dir().join(format!("rv-macho-fat-{}", std::process::id()));
        for magic in [
            [0xca, 0xfe, 0xba, 0xbe],
            [0xbe, 0xba, 0xfe, 0xca],
            [0xca, 0xfe, 0xba, 0xbf],
            [0xbf, 0xba, 0xfe, 0xca],
        ] {
            std::fs::write(&path, magic).unwrap();
            let err = check(&path, &X86_DYLIB).unwrap_err();
            assert!(
                err.contains("E-FORMAT") && err.contains("universal"),
                "{magic:x?}: {err}"
            );
        }
        std::fs::remove_file(&path).ok();
    }
}
