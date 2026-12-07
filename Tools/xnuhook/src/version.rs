// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The kernel's version stamp and the headers `newvers.pl` fills in (WP1.5).
//!
//! XNU reads its release from `$(OBJROOT)/xnuVersion` and stamps that into
//! every file carrying `###KERNEL_VERSION_*###` placeholders. Two of them are
//! needed to compile the kernel: `libkern/version.h`, which the KDP sources
//! include. The edge does
//! their work in one `sh -c`, because `Generate` carries an argv and not an
//! environment, and `newvers.pl` takes `OBJROOT` from the environment.

use super::Generate;
use std::path::{Path, PathBuf};

/// The kernel release ravynOS reports, in `newvers.pl`'s `major.minor.variant`
/// form. One place: `xnuVersion` and `version.h` both derive from it.
pub const KERNEL_VERSION: &str = "1.0.0";

pub fn plan(src: &Path, out: &Path, _target: &str) -> Result<Vec<Generate>, String> {
    let mut edges = Vec::new();

    let version_file = out.join("xnuVersion");
    edges.push(Generate {
        outputs: vec![version_file.clone()],
        inputs: Vec::new(),
        argv: vec![
            String::from("sh"),
            String::from("-c"),
            format!(
                "printf '%s\\n' {} > {}",
                quote(KERNEL_VERSION),
                quote(&version_file.display().to_string())
            ),
        ],
    });

    edges.push(stamp(
        src,
        out,
        src.join("libkern")
            .join("libkern")
            .join("version.h.template"),
        out.join("EXPORT_HDRS")
            .join("libkern")
            .join("libkern")
            .join("version.h"),
    )?);

    Ok(edges)
}

/// Copy `template` to `dest` and stamp it with `newvers.pl`. The edge reads
/// both the template and the version file, so a version change re-stamps.
fn stamp(src: &Path, out: &Path, template: PathBuf, dest: PathBuf) -> Result<Generate, String> {
    if !template.is_file() {
        return Err(format!(
            "E-HOOK-VERSION: {} is missing from the tree",
            template.display()
        ));
    }
    let script = src.join("config").join("newvers.pl");
    if !script.is_file() {
        return Err(format!(
            "E-HOOK-VERSION: {} is missing from the tree",
            script.display()
        ));
    }
    let dest_dir = dest
        .parent()
        .ok_or_else(|| format!("E-HOOK-VERSION: {} has no directory", dest.display()))?;
    Ok(Generate {
        outputs: vec![dest.clone()],
        inputs: vec![template.clone(), out.join("xnuVersion")],
        argv: vec![
            String::from("sh"),
            String::from("-c"),
            format!(
                "mkdir -p {dir} && cp {tpl} {dest} && env OBJROOT={out} SRCROOT={src} perl {script} {dest}",
                dir = quote(&dest_dir.display().to_string()),
                tpl = quote(&template.display().to_string()),
                dest = quote(&dest.display().to_string()),
                out = quote(&out.display().to_string()),
                src = quote(&src.display().to_string()),
                script = quote(&script.display().to_string()),
            ),
        ],
    })
}

/// Single-quote a shell word, so a path with a space survives the `sh -c`.
fn quote(word: &str) -> String {
    format!("'{}'", word.replace('\'', "'\\''"))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tree(name: &str) -> PathBuf {
        let root = std::env::temp_dir().join(format!("rv-version-{}-{name}", std::process::id(),));
        std::fs::create_dir_all(root.join("libkern/libkern")).unwrap();
        std::fs::create_dir_all(root.join("bsd/conf")).unwrap();
        std::fs::create_dir_all(root.join("config")).unwrap();
        std::fs::write(root.join("libkern/libkern/version.h.template"), "x\n").unwrap();
        std::fs::write(root.join("bsd/conf/vers.c"), "y\n").unwrap();
        std::fs::write(root.join("config/newvers.pl"), "\n").unwrap();
        root
    }

    #[test]
    fn the_stamp_names_the_version_file_and_both_headers() {
        let src = tree("stamp");
        let out = src.join("obj");
        std::fs::create_dir_all(&out).unwrap();
        let edges = plan(&src, &out, "x86_64-ravynos").unwrap();
        assert_eq!(edges.len(), 2);
        assert!(edges[0].outputs[0].ends_with("xnuVersion"));
        assert!(edges[1].outputs[0].ends_with("EXPORT_HDRS/libkern/libkern/version.h"));
        for edge in &edges {
            assert!(
                edge.argv[0] == "sh" && edge.argv[1] == "-c",
                "{:?}",
                edge.argv
            );
        }
        assert!(edges[1].inputs.contains(&out.join("xnuVersion")));
        std::fs::remove_dir_all(&src).ok();
    }

    #[test]
    fn a_missing_template_is_refused_not_invented() {
        let src = tree("missing");
        std::fs::remove_file(src.join("libkern/libkern/version.h.template")).unwrap();
        let out = src.join("obj");
        let err = plan(&src, &out, "x86_64-ravynos").unwrap_err();
        assert!(err.starts_with("E-HOOK-VERSION:"), "{err}");
        std::fs::remove_dir_all(&src).ok();
    }

    #[test]
    fn a_word_with_a_space_survives_the_shell() {
        assert_eq!(quote("/a b'c"), "'/a b'\\''c'");
    }
}
