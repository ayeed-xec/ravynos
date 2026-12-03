// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! `iig` turns the DriverKit interface files (`*.iig`) into C++ headers.
//!
//! The generator reads the subset of C++ that the IIG dialect uses: class and
//! struct declarations, enumerations, typedefs, `#define`d array bounds and
//! method declarations carrying IIG attributes (`KERNEL`, `LOCAL`, `TYPE(p)`,
//! `EXTENDS(cls)` and friends). It emits one header per input file, the
//! superclass include chain, and the `_iig_<Class>_methods` dispatch tables
//! that mirror `OSClassDescription` in `DriverKit/IORPC.h`.

mod emit;
mod parse;

use std::collections::BTreeMap;
use std::ffi::OsString;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

use parse::Unit;

fn usage() -> String {
    "usage: iig [--out DIR] FILE.iig...\n\
     \n\
     Generates one DriverKit C++ header per .iig input.\n\
     --out DIR   write headers to DIR (default: the current directory)"
        .to_string()
}

fn file_stem(path: &Path) -> Result<String, String> {
    path.file_stem()
        .and_then(|stem| stem.to_str())
        .map(str::to_string)
        .ok_or_else(|| format!("{}: input has no file stem", path.display()))
}

fn run(args: Vec<OsString>) -> Result<(), String> {
    let mut out_dir: Option<PathBuf> = None;
    let mut inputs: Vec<PathBuf> = Vec::new();
    let mut iter = args.into_iter().skip(1);
    while let Some(arg) = iter.next() {
        let text = arg
            .to_str()
            .ok_or_else(|| "arguments must be valid UTF-8".to_string())?;
        match text {
            "-h" | "--help" => {
                println!("{}", usage());
                return Ok(());
            }
            "--out" => {
                let value = iter
                    .next()
                    .ok_or_else(|| "--out needs a directory".to_string())?;
                out_dir = Some(PathBuf::from(value));
            }
            "--version" => {
                println!("iig {}", env!("CARGO_PKG_VERSION"));
                return Ok(());
            }
            _ if text.starts_with('-') => {
                return Err(format!("unknown option {text}\n{}", usage()));
            }
            _ => inputs.push(PathBuf::from(arg)),
        }
    }
    if inputs.is_empty() {
        return Err(usage());
    }

    let out_dir = out_dir.unwrap_or_else(|| PathBuf::from("."));
    fs::create_dir_all(&out_dir)
        .map_err(|err| format!("{}: {err}", out_dir.display()))?;

    // Parse everything first: an error leaves the output directory untouched.
    let mut units: Vec<(String, Unit)> = Vec::new();
    let mut class_to_stem: BTreeMap<String, String> = BTreeMap::new();
    for path in &inputs {
        let stem = file_stem(path)?;
        let source = fs::read_to_string(path)
            .map_err(|err| format!("{}: {err}", path.display()))?;
        let unit = parse::parse_unit(&source, &stem)
            .map_err(|err| format!("{}: {err}", path.display()))?;
        for class in &unit.classes {
            if !class.is_forward {
                class_to_stem.insert(class.name.clone(), stem.clone());
            }
        }
        units.push((stem, unit));
    }

    for (stem, unit) in &units {
        let header = emit::header(stem, unit, &class_to_stem);
        let path = out_dir.join(format!("{stem}.h"));
        fs::write(&path, header).map_err(|err| format!("{}: {err}", path.display()))?;
    }
    println!(
        "iig: wrote {} header(s) to {}",
        units.len(),
        out_dir.display()
    );
    Ok(())
}

fn main() -> ExitCode {
    match run(std::env::args_os().collect()) {
        Ok(()) => ExitCode::SUCCESS,
        Err(err) => {
            eprintln!("iig: error: {err}");
            ExitCode::FAILURE
        }
    }
}
