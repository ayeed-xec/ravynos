// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The arm64 board defines (WP1.5).
//! `osfmk/arm64/proc_reg.h:255` stops at `#error processor not supported`
//! without them, so no arm64 kernel source compiles.
//!
//! The names come from `makedefs/MakeInc.def:95`: every supported board has a
//! `MACHINE_FLAGS_ARM64_<board>` line, and `VMAPPLE`'s is
//! `-DARM64_BOARD_CONFIG_VMAPPLE -march=armv8.5a+sme2`. The board's own name is
//! a second define, not a spelling of the first: `proc_reg.h:249` and its
//! neighbours switch on `defined (VMAPPLE)` outright, and nothing else in the
//! tree defines it.
//!
//! The defines are flags, not files, so `plan` writes no edge; `compile` asks
//! `defines` for them.

use super::Generate;
use std::path::Path;

/// The board of the arm64 target (S05, ADR-11) and the `MakeInc.def` line it
/// takes. Only the virtual board is supported: the SoC boards need a device
/// tree ravynOS does not describe.
const ARM64_BOARD: (&str, &str) = ("RVVIRT", "VMAPPLE");

/// The `-D` flags a target's board compiles with (`MakeInc.def:88-95`).
///
/// `-march` is not returned: rv's rule decides the CPU for the target, and a
/// second `-march` here would fight it.
pub fn defines(target: &str, board: &str) -> Result<Vec<String>, String> {
    match (target, board) {
        ("x86_64-ravynos", "none") => Ok(Vec::new()),
        ("arm64-ravynos", b) if b == ARM64_BOARD.0 => Ok(vec![
            format!("-DARM64_BOARD_CONFIG_{}", ARM64_BOARD.1),
            format!("-D{}", ARM64_BOARD.1),
        ]),
        ("arm64-ravynos", other) => Err(format!(
            "E-HOOK-BOARD: '{other}' is not {}, the only arm64 board",
            ARM64_BOARD.0
        )),
        (other, _) => Err(format!(
            "E-HOOK-BOARD: no board defines for target '{other}'"
        )),
    }
}

pub fn plan(src: &Path, out: &Path, target: &str) -> Result<Vec<Generate>, String> {
    let _ = (src, out, target);
    Ok(Vec::new())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_arm64_board_defines_both_switch_names() {
        let flags = defines("arm64-ravynos", "RVVIRT").expect("defines");
        assert!(flags.contains(&String::from("-DARM64_BOARD_CONFIG_VMAPPLE")));
        assert!(flags.contains(&String::from("-DVMAPPLE")));
    }

    #[test]
    fn x86_64_gets_no_arm64_board_define() {
        let flags = defines("x86_64-ravynos", "none").expect("defines");
        assert!(!flags
            .iter()
            .any(|f| f.contains("BOARD_CONFIG") || f == "-DVMAPPLE"));
    }

    #[test]
    fn an_unknown_arm64_board_is_refused() {
        let err = defines("arm64-ravynos", "T8103").unwrap_err();
        assert!(err.contains("T8103"), "{err}");
    }
}
