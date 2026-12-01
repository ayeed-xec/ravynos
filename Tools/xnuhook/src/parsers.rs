// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! The XNU parsers upstream ships as Bison output (ADR-17). The shipped copies
//! are pruned from `Kernel/xnu` (VENDORS `prune`); these edges regenerate them
//! with byacc from the grammars, and only that output may be compiled.

use crate::Generate;
use std::path::{Path, PathBuf};

/// A grammar and the "to build" steps of its header comment: `bison -p
/// <prefix> <grammar>`, here byacc, writes `<stem>.tab.c`; the first
/// `LICENCE_LINES` of the grammar followed by that parser, with one `sed`
/// substitution, make `output`.
struct Grammar {
    path: &'static str,
    prefix: &'static str,
    stem: &'static str,
    /// Where upstream keeps the file: the compile finds the header as
    /// `<libkern/c++/...>` through `-I<out>/parsers/libkern`, as XNU's
    /// `INCFLAGS_GEN` finds it through `-I$(SRCROOT)/libkern`.
    output: &'static str,
    /// The `sed -e "s/<from>/<to>/"` of the header comment.
    from: &'static str,
    to: &'static str,
}

/// Both parsers link into one kernel, so each takes the prefix its header
/// comment names; an unprefixed `yyparse` would clash. The XML grammar
/// declares `%pure_parser` itself, so no `-P` is passed.
const GRAMMARS: &[Grammar] = &[
    // OSUnserialize.y:41-43
    Grammar {
        path: "libkern/c++/OSUnserialize.y",
        prefix: "OSUnserialize",
        stem: "OSUnserialize",
        output: "libkern/c++/OSUnserialize.cpp",
        from: "stdio.h",
        to: "stddef.h",
    },
    // OSUnserializeXML.y:38-40
    Grammar {
        path: "libkern/c++/OSUnserializeXML.y",
        prefix: "OSUnserializeXML",
        stem: "OSUnserializeXML",
        output: "libkern/libkern/c++/OSUnserializeXMLSharedImplementation.h",
        from: "#include <stdio.h>",
        to: "",
    },
];

/// The grammars' `head -50`: their licence header.
const LICENCE_LINES: usize = 50;

/// The edges, refused if a `pruned` file exists: rv's copy starts from the
/// pruned tree, so such a file came back through a patch. `hook` is this
/// executable, which runs the text post-steps (`xnuhook --post`).
pub fn plan(
    src: &Path,
    out: &Path,
    byacc: &Path,
    hook: &Path,
    pruned: &[PathBuf],
) -> Result<Vec<Generate>, String> {
    if let Some(stale) = pruned.iter().find(|p| p.exists()) {
        return Err(format!(
            "E-PRUNED: {} is pruned in VENDORS and must stay out of the tree (ADR-17)",
            stale.display()
        ));
    }
    let dir = out.join("parsers");
    let mut edges = Vec::new();
    for g in GRAMMARS {
        let grammar = src.join(g.path);
        if !grammar.is_file() {
            return Err(format!(
                "E-HOOK-SOURCE: {} does not exist",
                grammar.display()
            ));
        }
        let parser = dir.join(format!("{}.tab.c", g.stem));
        let output = dir.join(g.output);
        edges.push(Generate {
            argv: vec![
                byacc.display().to_string(),
                "-p".to_string(),
                g.prefix.to_string(),
                "-o".to_string(),
                parser.display().to_string(),
                grammar.display().to_string(),
            ],
            outputs: vec![parser.clone()],
            inputs: vec![grammar.clone()],
        });
        edges.push(Generate {
            argv: vec![
                hook.display().to_string(),
                "--post".to_string(),
                grammar.display().to_string(),
                parser.display().to_string(),
                output.display().to_string(),
                g.from.to_string(),
                g.to.to_string(),
            ],
            outputs: vec![output],
            inputs: vec![grammar, parser, hook.to_path_buf()],
        });
    }
    Ok(edges)
}

/// `head -50 <grammar>`, then `sed -e "s/<from>/<to>/" < <parser>`: the
/// first `from` on each line of the parser becomes `to`. `from` is matched
/// as plain text, where sed reads the `.` of `stdio.h` as any character;
/// byacc's output holds no line on which the two differ. A parser without
/// `from` is an error: the post-step would change nothing, so byacc's
/// output is not what the grammar's header comment was written for.
fn post_text(grammar: &str, parser: &str, from: &str, to: &str) -> Result<String, String> {
    if !parser.contains(from) {
        return Err(format!(
            "E-HOOK-STEP: the parser holds no {from:?} for the post-step to replace"
        ));
    }
    let mut text: String = grammar.split_inclusive('\n').take(LICENCE_LINES).collect();
    for line in parser.split_inclusive('\n') {
        text.push_str(&line.replacen(from, to, 1));
    }
    Ok(text)
}

/// The `xnuhook --post` step a plan edge runs.
pub fn post(
    grammar: &Path,
    parser: &Path,
    output: &Path,
    from: &str,
    to: &str,
) -> Result<(), String> {
    let read = |path: &Path| {
        std::fs::read_to_string(path)
            .map_err(|e| format!("E-HOOK-STEP: cannot read {}: {e}", path.display()))
    };
    let text = post_text(&read(grammar)?, &read(parser)?, from, to)?;
    std::fs::write(output, text)
        .map_err(|e| format!("E-HOOK-STEP: cannot write {}: {e}", output.display()))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    /// A tree under a directory of its own for each test and test run, holding
    /// the `grammars` given.
    fn fake_xnu(test: &str, grammars: &[Grammar]) -> PathBuf {
        let dir = crate::test_dir(test);
        for g in grammars {
            let path = dir.join(g.path);
            fs::create_dir_all(path.parent().unwrap()).unwrap();
            fs::write(path, "%%\n").unwrap();
        }
        dir
    }

    fn argv(edge: &Generate) -> Vec<&str> {
        edge.argv.iter().map(String::as_str).collect()
    }

    #[test]
    fn each_grammar_gets_its_own_prefix() {
        let src = fake_xnu("prefix", GRAMMARS);
        let edges = plan(
            &src,
            Path::new("/o"),
            Path::new("/t/byacc"),
            Path::new("/h"),
            &[],
        )
        .unwrap();
        assert_eq!(edges.len(), 4);
        assert_eq!(edges[0].argv[1..3], ["-p", "OSUnserialize"]);
        assert_eq!(edges[2].argv[1..3], ["-p", "OSUnserializeXML"]);
        assert_eq!(
            edges[2].outputs,
            [PathBuf::from("/o/parsers/OSUnserializeXML.tab.c")]
        );
        assert!(edges.iter().all(|e| !e.argv.contains(&"-P".to_string())));
    }

    /// The header comments' post-steps follow each byacc edge and write the
    /// file where the compile includes it from.
    #[test]
    fn the_post_steps_turn_byacc_output_into_the_shipped_files() {
        let src = fake_xnu("post", GRAMMARS);
        let edges = plan(
            &src,
            Path::new("/o"),
            Path::new("/t/byacc"),
            Path::new("/h"),
            &[],
        )
        .unwrap();
        let xml = src.join("libkern/c++/OSUnserializeXML.y");
        let xml = xml.to_str().unwrap();
        assert_eq!(
            argv(&edges[3]),
            [
                "/h",
                "--post",
                xml,
                "/o/parsers/OSUnserializeXML.tab.c",
                "/o/parsers/libkern/libkern/c++/OSUnserializeXMLSharedImplementation.h",
                "#include <stdio.h>",
                "",
            ]
        );
        assert_eq!(
            edges[3].inputs,
            [
                PathBuf::from(xml),
                PathBuf::from("/o/parsers/OSUnserializeXML.tab.c"),
                PathBuf::from("/h"),
            ]
        );
        assert_eq!(argv(&edges[1])[5..], ["stdio.h", "stddef.h"]);
        assert_eq!(
            edges[1].outputs,
            [PathBuf::from("/o/parsers/libkern/c++/OSUnserialize.cpp")]
        );
    }

    /// `head -50` keeps 50 lines, or all of a shorter file; `sed s///`
    /// without `g` changes only the first match on a line.
    #[test]
    fn post_text_is_head_then_sed() {
        let grammar: String = (1..=60).map(|n| format!("{n}\n")).collect();
        let text = post_text(
            &grammar,
            "<stdio.h> <stdio.h>\nx\n<stdio.h>",
            "stdio.h",
            "stddef.h",
        )
        .unwrap();
        let (head, rest) = text.split_at(grammar.find("51\n").unwrap());
        assert_eq!(head.lines().last(), Some("50"));
        assert_eq!(rest, "<stddef.h> <stdio.h>\nx\n<stddef.h>");
        assert_eq!(
            post_text("a\nb", "#include <stdio.h>\n", "#include <stdio.h>", ""),
            Ok(String::from("a\nb\n"))
        );
    }

    /// A post-step whose text is not in the parser changes nothing, which
    /// means byacc wrote something the grammar's header did not expect.
    #[test]
    fn a_post_step_that_matches_nothing_is_refused() {
        let err = post_text("a\n", "#include <stdlib.h>\n", "#include <stdio.h>", "").unwrap_err();
        assert!(
            err.starts_with("E-HOOK-STEP") && err.contains("stdio.h"),
            "{err}"
        );
    }

    #[test]
    fn a_pruned_file_that_came_back_is_refused() {
        let src = fake_xnu("pruned", GRAMMARS);
        let stale = "iokit/System/OSUnserializeXMLSharedImplementation.h";
        let path = src.join(stale);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(&path, "bison output").unwrap();
        let pruned = [src.join("libkern/c++/OSUnserialize.cpp"), src.join(stale)];
        let byacc = Path::new("byacc");
        let err = plan(&src, Path::new("/o"), byacc, Path::new("/h"), &pruned).unwrap_err();
        assert!(err.starts_with("E-PRUNED"), "{err}");
        assert!(plan(&src, Path::new("/o"), byacc, Path::new("/h"), &pruned[..1]).is_ok());
    }

    #[test]
    fn a_missing_grammar_is_an_error() {
        let src = fake_xnu("missing", &GRAMMARS[..1]);
        let err = plan(
            &src,
            Path::new("/o"),
            Path::new("byacc"),
            Path::new("/h"),
            &[],
        )
        .unwrap_err();
        assert!(err.starts_with("E-HOOK-SOURCE"), "{err}");
    }
}
