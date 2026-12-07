// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `rv hostinfo`: the `sw_vers` answers XNU's makedefs asks for, read from rv's
//! own constants instead of Apple's binary.
//!
//! MakeInc.cmd assigns `HOST_OS_VERSION` from `sw_vers -productVersion`
//! (`Kernel/xnu/makedefs/MakeInc.cmd:358-359`), and the host build uses it as
//! `-mmacosx-version-min` (`Kernel/xnu/SETUP/config/Makefile:12`). The other
//! questions `sw_vers` answers — product name and build version — are asked by
//! the tree's probes and tests (`Tests/probes/run.sh:113,151-152`,
//! `Kernel/xnu/tools/tests/execperf/test.sh:9`).
//!
//! The values are the ADR-01 target generation, the same ones the design gives
//! `SystemVersion.plist` (`Docs/design/SYSTEM-DESIGN.md:65,3731-3733`): macOS
//! 27.2.1, build 26B131.
//!
//! A build that needs a different host generation can override each answer
//! with `RV_HOST_PRODUCT_NAME`, `RV_HOST_PRODUCT_VERSION` or
//! `RV_HOST_BUILD_VERSION`; rv never runs a shell or another host tool.

use std::path::Path;

/// The product name applications compare against (SYSTEM-DESIGN.md, "Branding
/// decision"): user-visible branding is ravynOS, but the values APIs return
/// stay macOS-compatible.
const PRODUCT_NAME: &str = "macOS";

/// ADR-01: the user-space ABI target is macOS 27.2.1.
const PRODUCT_VERSION: &str = "27.2.1";

/// ADR-01: the build number of that target generation.
const BUILD_VERSION: &str = "26B131";

/// What the caller asked for; `sw_vers` with no flag prints all three.
#[derive(Debug, PartialEq, Eq)]
pub enum Query {
    ProductName,
    ProductVersion,
    BuildVersion,
    All,
}

/// The answers the caller supplies, so `answer` is pure and testable.
pub struct Context<'a> {
    pub product_name: &'a str,
    pub product_version: &'a str,
    pub build_version: &'a str,
}

/// Parse sw_vers' argument list. The flags are the three makedefs and the
/// tree's scripts use; no flag means print them all. An unknown flag is a
/// caller mistake, not a query we silently ignore.
pub fn parse(args: &[String]) -> Result<Query, String> {
    let mut query = Query::All;
    for arg in args {
        query = match arg.as_str() {
            "-productName" | "--productName" => Query::ProductName,
            "-productVersion" | "--productVersion" => Query::ProductVersion,
            "-buildVersion" | "--buildVersion" => Query::BuildVersion,
            other => {
                return Err(format!(
                    "error: sw_vers: unsupported query '{other}'; rv answers \
                     -productName, -productVersion and -buildVersion"
                ))
            }
        };
    }
    Ok(query)
}

/// The answer for `query`, or the message to print on the error stream.
pub fn answer(query: &Query, ctx: &Context) -> Result<String, String> {
    match query {
        Query::ProductName => Ok(ctx.product_name.to_string()),
        Query::ProductVersion => Ok(ctx.product_version.to_string()),
        Query::BuildVersion => Ok(ctx.build_version.to_string()),
        Query::All => Ok(format!(
            "ProductName:\t{}\nProductVersion:\t{}\nBuildVersion:\t{}",
            ctx.product_name, ctx.product_version, ctx.build_version
        )),
    }
}

/// The values this process answers with: the ADR-01 constants, unless the
/// environment overrode them.
pub struct Values {
    pub product_name: String,
    pub product_version: String,
    pub build_version: String,
}

fn from_env(name: &str, default: &str) -> String {
    std::env::var(name).unwrap_or_else(|_| default.to_string())
}

/// Read the answers once, so a caller that both prints and exports them cannot
/// see two different values.
pub fn values() -> Values {
    Values {
        product_name: from_env("RV_HOST_PRODUCT_NAME", PRODUCT_NAME),
        product_version: from_env("RV_HOST_PRODUCT_VERSION", PRODUCT_VERSION),
        build_version: from_env("RV_HOST_BUILD_VERSION", BUILD_VERSION),
    }
}

/// The environment that stops makedefs calling `sw_vers` at all.
///
/// `MakeInc.cmd:358-359` assigns `HOST_OS_VERSION` from
/// `$(shell sw_vers -productVersion)` only *inside*
/// `ifeq ($(origin HOST_OS_VERSION),undefined)`, so exporting the variable
/// makes that line unreachable. That is why this needs no entry under
/// `Kernel/patches`: the guard is XNU's own, not something we added.
pub fn environment() -> Vec<(&'static str, String)> {
    vec![("HOST_OS_VERSION", values().product_version)]
}

/// `rv hostinfo [-productName|-productVersion|-buildVersion]`: the answers
/// `sw_vers` would give, for a person or a script. The build does not call
/// this front end — [`environment`] is what keeps makedefs off `sw_vers` — and
/// the tree is unused, which keeps the signature stable if an answer ever
/// needs to come from it.
pub fn run(_tree: &Path, args: &[String]) -> Result<(), String> {
    let values = values();
    let ctx = Context {
        product_name: &values.product_name,
        product_version: &values.product_version,
        build_version: &values.build_version,
    };

    let query = parse(args)?;
    println!("{}", answer(&query, &ctx)?);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn args(list: &[&str]) -> Vec<String> {
        list.iter().map(|s| s.to_string()).collect()
    }

    fn ctx() -> Context<'static> {
        Context {
            product_name: "macOS",
            product_version: "27.2.1",
            build_version: "26B131",
        }
    }

    #[test]
    fn the_product_name_is_the_compatible_one() {
        assert_eq!(
            answer(&Query::ProductName, &ctx()).unwrap(),
            "macOS".to_string()
        );
    }

    #[test]
    fn the_product_version_is_the_adr_01_generation() {
        assert_eq!(
            answer(&Query::ProductVersion, &ctx()).unwrap(),
            "27.2.1".to_string()
        );
    }

    #[test]
    fn the_build_version_is_the_adr_01_build() {
        assert_eq!(
            answer(&Query::BuildVersion, &ctx()).unwrap(),
            "26B131".to_string()
        );
    }

    #[test]
    fn no_flag_prints_all_three() {
        assert_eq!(
            answer(&Query::All, &ctx()).unwrap(),
            "ProductName:\tmacOS\nProductVersion:\t27.2.1\nBuildVersion:\t26B131"
        );
    }

    #[test]
    fn every_sw_vers_query_in_makedefs_is_understood() {
        // Read from the vendored makedefs so a new upstream query fails here
        // rather than halfway through a build.
        let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../Kernel/xnu/makedefs");
        let mut seen = 0;
        for entry in std::fs::read_dir(&dir).expect("the vendored makedefs directory") {
            let path = entry.expect("a makedefs entry").path();
            if !path.is_file() {
                continue;
            }
            let text = std::fs::read_to_string(&path).unwrap_or_default();
            for call in text.split("sw_vers").skip(1) {
                let tail = call.lines().next().unwrap_or("").trim_start();
                let flag = tail
                    .split_whitespace()
                    .next()
                    .unwrap_or("")
                    // The call ends with the make `)`; the flag is what is left.
                    .trim_end_matches(')');
                let probe = if flag.is_empty() {
                    args(&[])
                } else {
                    args(&[flag])
                };
                assert!(
                    parse(&probe).is_ok(),
                    "unhandled sw_vers query in {}: {flag:?}",
                    path.display()
                );
                seen += 1;
            }
        }
        assert!(seen > 0, "the vendored makedefs no longer calls sw_vers?");
    }

    #[test]
    fn an_unknown_query_is_an_error_not_an_absence() {
        let err = parse(&args(&["-frobnicate"])).unwrap_err();
        assert!(err.contains("unsupported query"), "{err}");
    }

    #[test]
    fn the_environment_carries_the_version_makedefs_asks_for() {
        let env = environment();
        let version = values().product_version;
        assert_eq!(
            env.iter()
                .find(|(name, _)| *name == "HOST_OS_VERSION")
                .map(|(_, value)| value.as_str()),
            Some(version.as_str())
        );
    }

    /// The real guard, read from XNU's own `MakeInc.cmd`: `HOST_OS_VERSION` is
    /// only taken from `sw_vers` when make sees no origin for it. Run GNU make
    /// on that exact condition, with the shell command rigged to say its name
    /// on stderr, and prove the command never runs when rv exports the value.
    #[test]
    fn exporting_the_version_keeps_make_off_sw_vers() {
        let dir = std::env::temp_dir().join(format!("rv-hostinfo-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let makefile = dir.join("Makefile");
        let text = "\
ifeq ($(origin HOST_OS_VERSION),undefined)
export HOST_OS_VERSION := $(shell echo SHOULD-NOT-RUN 1>&2 ; echo bad)
endif
all:
\t@echo $(HOST_OS_VERSION)
";
        std::fs::write(&makefile, text).unwrap();
        let mut cmd = std::process::Command::new("make");
        cmd.arg("-s").arg("-f").arg(&makefile).arg("all");
        for (name, value) in environment() {
            cmd.env(name, value);
        }
        let out = cmd.output().expect("make is needed to prove the guard");
        let stdout = String::from_utf8_lossy(&out.stdout);
        let stderr = String::from_utf8_lossy(&out.stderr);
        assert!(out.status.success(), "make failed: {stderr}");
        assert_eq!(stdout.trim(), values().product_version);
        assert!(
            !stderr.contains("SHOULD-NOT-RUN"),
            "make still ran the sw_vers line: {stderr}"
        );
        std::fs::remove_file(&makefile).unwrap();
        let _ = std::fs::remove_dir(&dir);
    }
}
