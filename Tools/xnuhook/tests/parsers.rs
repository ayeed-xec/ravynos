// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Runs xnuhook on the vendored `Kernel/xnu`, then executes the plan's
//! generate edges with a real byacc, as rv's ninja edges do. byacc comes from
//! `BYACC` or from PATH (the stage-1 build tools); without one the test fails
//! rather than skipping.

use std::path::{Path, PathBuf};
use std::process::Command;

fn root() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../..")
}

fn byacc() -> PathBuf {
    if let Some(path) = std::env::var_os("BYACC") {
        return PathBuf::from(path);
    }
    std::env::var_os("PATH")
        .and_then(|paths| {
            std::env::split_paths(&paths)
                .map(|dir| dir.join("byacc"))
                .find(|p| p.is_file())
        })
        .expect("byacc not found: build the stage-1 tools (rv bootstrap buildtools) and put their bin on PATH")
}

/// `unifdef` for the doconf edges, found the way byacc is: `UNIFDEF`, else
/// PATH, which the gates put the stage-1 build tools on.
fn unifdef() -> PathBuf {
    if let Some(path) = std::env::var_os("UNIFDEF") {
        return PathBuf::from(path);
    }
    std::env::var_os("PATH")
        .and_then(|paths| {
            std::env::split_paths(&paths)
                .map(|dir| dir.join("unifdef"))
                .find(|p| p.is_file())
        })
        .expect("unifdef not found: build the stage-1 tools (rv bootstrap buildtools) and put their bin on PATH")
}

/// A tree root as rv lays it out: `VENDORS` and the xnu manifest from the
/// real tree, and the request and its `out` at `build/<target>/xnu`.
/// `vendors` is the text of `VENDORS`. Each test and test run has its own.
fn scratch(name: &str, vendors: &str) -> PathBuf {
    let dir = Path::new(env!("CARGO_TARGET_TMPDIR")).join(format!("{name}-{}", std::process::id()));
    std::fs::create_dir_all(dir.join("Kernel")).unwrap();
    std::fs::write(dir.join("VENDORS"), vendors).unwrap();
    std::fs::copy(
        root().join("Kernel/manifest.toml"),
        dir.join("Kernel/manifest.toml"),
    )
    .unwrap();
    dir
}

fn vendors() -> String {
    std::fs::read_to_string(root().join("VENDORS")).unwrap()
}

fn out_dir(dir: &Path) -> PathBuf {
    dir.join("build/x86_64-ravynos/xnu")
}

fn request(dir: &Path, src: &Path, fields: &str) -> PathBuf {
    std::fs::create_dir_all(out_dir(dir)).unwrap();
    let req = out_dir(dir).join("request.json");
    let text = format!(
        r#"{{"version": 1, "component": "xnu", "target": "x86_64-ravynos",
            {fields} "src": "{}", "out": "{}",
            "tools": {{"byacc": "{}", "unifdef": "{}"}}}}"#,
        src.display(),
        out_dir(dir).display(),
        byacc().display(),
        unifdef().display()
    );
    std::fs::write(&req, text).unwrap();
    req
}

const FIELDS: &str = r#""config": "RELEASE", "board": "none","#;

fn hook(req: &Path) -> std::process::Output {
    Command::new(env!("CARGO_BIN_EXE_xnuhook"))
        .arg("--request")
        .arg(req)
        .output()
        .unwrap()
}

#[test]
fn plan_regenerates_both_parsers_with_byacc() {
    let dir = scratch("regen", &vendors());
    let req = request(&dir, &root().join("Kernel/xnu"), FIELDS);
    let out = hook(&req);
    assert!(
        out.status.success(),
        "{}",
        String::from_utf8_lossy(&out.stderr)
    );

    let plan: serde_json::Value =
        serde_json::from_slice(&std::fs::read(out_dir(&dir).join("plan.json")).unwrap()).unwrap();
    assert_eq!(plan["version"], 1);
    // The pruned list comes from VENDORS, through the manifest's
    // source_root, so a change to either must re-run the hook.
    assert_eq!(plan["inputs"][0], dir.join("VENDORS").to_str().unwrap());
    assert_eq!(
        plan["inputs"][1],
        dir.join("Kernel/manifest.toml").to_str().unwrap()
    );
    // Then the grammars, once each; a file an edge writes is not one. The
    // export step adds the headers it copies and the Makefiles it reads,
    // for `osfmk/libsa` and for `bsd/sys`.
    let grammars = root().join("Kernel/xnu/libkern/c++");
    let libsa = root().join("Kernel/xnu/osfmk/libsa");
    let bsdsys = root().join("Kernel/xnu/bsd/sys");
    let inputs: Vec<&str> = plan["inputs"]
        .as_array()
        .unwrap()
        .iter()
        .map(|v| v.as_str().unwrap())
        .collect();
    for name in [
        grammars.join("OSUnserialize.y"),
        grammars.join("OSUnserializeXML.y"),
        libsa.join("stdlib.h"),
        libsa.join("string.h"),
        libsa.join("Makefile"),
        bsdsys.join("Makefile"),
    ] {
        let path = name.to_str().unwrap();
        assert_eq!(
            inputs.iter().filter(|i| **i == path).count(),
            1,
            "{} is not named exactly once",
            name.display()
        );
    }
    let edges = plan["generate"].as_array().unwrap();
    let exports = edges.iter().filter(|e| e["argv"][1] == "--export").count();
    let sys_copies = edges
        .iter()
        .filter(|e| {
            e["outputs"][0]
                .as_str()
                .unwrap()
                .contains("/EXPORT_HDRS/bsd/sys/")
        })
        .count();
    // `osfmk/libsa` exports `<string.h>` and its `EXTRA_MI` `<stdlib.h>`;
    // `bsd/sys` exports what its Makefile lists; `security` exports its seven
    // `PRIVATE_KERNELFILES`; `osfmk/mach` and `osfmk/machine` export the names
    // their `EXPORT_MI_LIST`s hold. The directories are counted, not their
    // header counts: those move with the tree, and the plan must follow.
    let of = |dir: &str| -> usize {
        edges
            .iter()
            .filter(|e| {
                e["outputs"][0]
                    .as_str()
                    .unwrap()
                    .contains(&format!("/EXPORT_HDRS/{dir}/"))
            })
            .count()
    };
    assert!(
        exports >= 2 + 7 + sys_copies,
        "{exports} exports, {sys_copies} sys"
    );
    assert!(
        edges.iter().any(|e| e["outputs"][0]
            .as_str()
            .unwrap()
            .ends_with("/EXPORT_HDRS/osfmk/string.h")),
        "osfmk/libsa exports <string.h>"
    );
    for dir in ["security", "osfmk/mach", "osfmk/machine"] {
        assert!(of(dir) > 0, "{dir} exports nothing");
    }
    assert_eq!(
        inputs
            .iter()
            .filter(|p| p.starts_with(bsdsys.to_str().unwrap()) && p.ends_with(".h"))
            .count(),
        sys_copies,
        "every copied bsd/sys header is an input, and nothing else"
    );
    for edge in edges {
        let argv: Vec<&str> = edge["argv"]
            .as_array()
            .unwrap()
            .iter()
            .map(|a| a.as_str().unwrap())
            .collect();
        // ninja does not create an edge's output directories, and no rule
        // here does either: the hook leaves them in place, and this executor
        // creates them only because it replays edges out of order.
        for output in edge["outputs"].as_array().unwrap() {
            let parent = Path::new(output.as_str().unwrap()).parent().unwrap();
            std::fs::create_dir_all(parent).unwrap();
        }
        let output = Command::new(argv[0]).args(&argv[1..]).output().unwrap();
        assert!(
            output.status.success(),
            "{argv:?}: {}",
            String::from_utf8_lossy(&output.stderr)
        );
    }

    // The export edges laid the headers out where XNU's include path looks:
    // `<out>/EXPORT_HDRS/osfmk/string.h`, and `<stdlib.h>` for byacc's
    // skeleton beyond the Makefile's list.
    for name in ["string.h", "stdlib.h"] {
        let exported = out_dir(&dir).join("EXPORT_HDRS/osfmk").join(name);
        assert_eq!(
            std::fs::read(&exported).unwrap(),
            std::fs::read(root().join("Kernel/xnu/osfmk/libsa").join(name)).unwrap()
        );
    }

    let parsers = out_dir(&dir).join("parsers");
    let read = |path: &str| std::fs::read_to_string(parsers.join(path)).unwrap();
    let classic = read("OSUnserialize.tab.c");
    let xml = read("OSUnserializeXML.tab.c");
    for text in [&classic, &xml] {
        assert!(text.contains("#define YYBYACC"), "not byacc output");
    }
    // Both parsers link into one kernel: their entry points must differ.
    assert!(classic.contains("#define yyparse    OSUnserializeparse"));
    assert!(xml.contains("#define yyparse    OSUnserializeXMLparse"));
    // Only the XML grammar is reentrant, and it takes its state as the
    // yyparse parameter the grammar defines.
    assert!(classic.contains("#define YYPURE 0"));
    assert!(xml.contains("#define YYPURE 1"));
    assert!(xml.contains("#define YYPARSE_PARAM   state"));

    // The post-steps of the grammars' header comments: the first 50 lines of
    // the grammar, its licence header, then the parser with stdio.h swapped
    // or dropped. byacc includes <stdio.h> once, for YYDEBUG's printf.
    let grammar = |name: &str| {
        let text =
            std::fs::read_to_string(root().join("Kernel/xnu/libkern/c++").join(name)).unwrap();
        text.split_inclusive('\n').take(50).collect::<String>()
    };
    for (output, grammar, parser, from, to) in [
        (
            "libkern/c++/OSUnserialize.cpp",
            grammar("OSUnserialize.y"),
            &classic,
            "#include <stdio.h>",
            "#include <stddef.h>",
        ),
        (
            "libkern/libkern/c++/OSUnserializeXMLSharedImplementation.h",
            grammar("OSUnserializeXML.y"),
            &xml,
            "#include <stdio.h>",
            "",
        ),
    ] {
        assert!(grammar.contains("@APPLE_OSREFERENCE_LICENSE_HEADER_START@"));
        assert_eq!(parser.matches(from).count(), 1, "{output}");
        assert_eq!(
            read(output),
            grammar + &parser.replace(from, to),
            "{output}"
        );
    }
}

/// The skywalk headers land flat: `bsd/skywalk/os_skywalk.h:33` includes
/// `<skywalk/os_channel.h>`, and `bsd/skywalk/Makefile:9` puts the sub-
/// directories that hold the rest of the family under the same
/// `EXPORT_MI_DIR = skywalk`, so every one of them is exported to a single
/// `EXPORT_HDRS/bsd/skywalk/` directory.
#[test]
fn plan_exports_the_skywalk_headers_flat() {
    let dir = scratch("skywalk-plan", &vendors());
    let req = request(&dir, &root().join("Kernel/xnu"), FIELDS);
    let out = hook(&req);
    assert!(
        out.status.success(),
        "{}",
        String::from_utf8_lossy(&out.stderr)
    );
    let plan: serde_json::Value =
        serde_json::from_slice(&std::fs::read(out_dir(&dir).join("plan.json")).unwrap()).unwrap();
    let outputs: Vec<String> = plan["generate"]
        .as_array()
        .unwrap()
        .iter()
        .flat_map(|edge| edge["outputs"].as_array().unwrap())
        .filter_map(|path| path.as_str().map(str::to_string))
        .collect();
    // `os_skywalk.h` is bsd/skywalk's own export; the other three come from
    // channel/, nexus/ and packet/ respectively.
    for name in ["os_skywalk.h", "os_channel.h", "os_nexus.h", "os_packet.h"] {
        let wanted = format!("EXPORT_HDRS/bsd/skywalk/{name}");
        assert!(
            outputs.iter().any(|path| path.ends_with(&wanted)),
            "{wanted} is not in the plan"
        );
    }
}

#[test]
fn same_request_same_plan() {
    let dir = scratch("determinism", &vendors());
    let req = request(&dir, &root().join("Kernel/xnu"), FIELDS);
    assert!(hook(&req).status.success());
    let first = std::fs::read(out_dir(&dir).join("plan.json")).unwrap();
    assert!(hook(&req).status.success());
    assert_eq!(
        first,
        std::fs::read(out_dir(&dir).join("plan.json")).unwrap()
    );
}

/// The request holds exactly the S01 fields: an extra key and a missing one
/// are both refused, and so is a request that cannot be read.
#[test]
fn a_request_outside_the_contract_is_rejected() {
    let dir = scratch("request-absent", &vendors());
    let out = hook(&out_dir(&dir).join("request.json"));
    assert!(!out.status.success());
    let stderr = String::from_utf8_lossy(&out.stderr);
    assert!(stderr.contains("E-HOOK-REQUEST: cannot read"), "{stderr}");

    for (case, fields) in [
        (
            "extra",
            r#""config": "RELEASE", "board": "none", "jobs": 8,"#,
        ),
        ("missing", r#""config": "RELEASE","#),
    ] {
        let dir = scratch(&format!("request-{case}"), &vendors());
        let out = hook(&request(&dir, &root().join("Kernel/xnu"), fields));
        assert!(!out.status.success(), "{case}");
        let stderr = String::from_utf8_lossy(&out.stderr);
        assert!(stderr.contains("E-HOOK-REQUEST"), "{case}: {stderr}");
    }
}

/// The hook refuses a source tree holding a file that VENDORS prunes for
/// xnu, whatever VENDORS lists: here a file the real tree does hold. The
/// entry is the one whose path holds the manifest's source_root, as rv
/// picks it, whatever its name.
#[test]
fn a_file_vendors_prunes_is_refused_in_src() {
    let text = vendors()
        .replacen(
            "prune      = [",
            r#"prune      = ["libkern/c++/OSUnserializeXML.cpp", "#,
            1,
        )
        .replacen(r#"name       = "xnu""#, r#"name       = "kernel""#, 1);
    // The edits follow the real file's spacing; say so if it moved on.
    assert!(
        text.contains("OSUnserializeXML.cpp") && text.contains(r#""kernel""#),
        "VENDORS no longer lines up with this test's edits"
    );
    let dir = scratch("vendors-prune", &text);
    let out = hook(&request(&dir, &root().join("Kernel/xnu"), FIELDS));
    assert!(!out.status.success());
    let stderr = String::from_utf8_lossy(&out.stderr);
    assert!(
        stderr.contains("E-PRUNED") && stderr.contains("OSUnserializeXML.cpp is"),
        "{stderr}"
    );
}

#[test]
fn the_plan_needs_no_directory_made_for_it() {
    // A fresh tree has no parsers/ at all, and ninja will not make one: every
    // edge is run exactly as the plan gives it, so the hook must have left
    // parsers/ and parsers/libkern/c++ in place before the first edge runs.
    let dir = scratch("no-dirs", &vendors());
    let req = request(&dir, &root().join("Kernel/xnu"), FIELDS);
    let out = hook(&req);
    assert!(
        out.status.success(),
        "{}",
        String::from_utf8_lossy(&out.stderr)
    );
    let plan: serde_json::Value =
        serde_json::from_slice(&std::fs::read(out_dir(&dir).join("plan.json")).unwrap()).unwrap();
    for edge in plan["generate"].as_array().unwrap() {
        let argv: Vec<&str> = edge["argv"]
            .as_array()
            .unwrap()
            .iter()
            .map(|a| a.as_str().unwrap())
            .collect();
        let output = Command::new(argv[0]).args(&argv[1..]).output().unwrap();
        assert!(
            output.status.success(),
            "{argv:?}: {}",
            String::from_utf8_lossy(&output.stderr)
        );
        for written in edge["outputs"].as_array().unwrap() {
            assert!(
                Path::new(written.as_str().unwrap()).is_file(),
                "{written} was not written"
            );
        }
    }
}

#[test]
fn bad_usage_exits_2() {
    let out = Command::new(env!("CARGO_BIN_EXE_xnuhook"))
        .arg("--plan")
        .output()
        .unwrap();
    assert_eq!(out.status.code(), Some(2));
}
