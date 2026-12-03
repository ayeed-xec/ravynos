// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Header emitter for the parsed IIG model.
//!
//! Each header is self-describing: it includes `DriverKit/IOReturn.h`, the
//! generated headers of its superclass chain, forward declarations for every
//! class in the input set, and the `_iig_<Class>_methods` tables that mirror
//! the `OSClassDescription` layout in `DriverKit/IORPC.h`.

use std::collections::BTreeMap;
use std::fmt::Write as _;

use crate::parse::{ClassDecl, Item, Unit, OPT_INVOKEREPLY, OPT_KERNEL, OPT_LOCAL, OPT_LOCALHOST,
    OPT_LOCALONLY, OPT_NATIVE, OPT_PORTCOPYSEND, OPT_PORTMAKESEND, OPT_REMOTE, OPT_REPLY,
    OPT_TARGET};

fn guard(stem: &str) -> String {
    let mut out = String::from("_IIG_");
    for ch in stem.chars() {
        if ch.is_ascii_alphanumeric() {
            out.push(ch.to_ascii_uppercase());
        } else {
            out.push('_');
        }
    }
    out.push_str("_H");
    out
}

fn dependency_include(include: &str) -> String {
    let header = include.trim_end_matches(".iig");
    format!("#include <{header}.h>")
}

fn emit_class(out: &mut String, class: &ClassDecl) {
    if class.is_forward {
        writeln!(out, "{} {};", class.keyword, class.name).unwrap();
        return;
    }
    if let Some(body) = &class.raw_body {
        match &class.base {
            Some(base) => writeln!(out, "{} {} : public {}", class.keyword, class.name, base).unwrap(),
            None => writeln!(out, "{} {}", class.keyword, class.name).unwrap(),
        }
        writeln!(out, "{{").unwrap();
        if !body.is_empty() {
            writeln!(out, "    {body}").unwrap();
        }
        writeln!(out, "}};").unwrap();
        return;
    }
    match &class.base {
        Some(base) => writeln!(out, "{} {} : public {}", class.keyword, class.name, base).unwrap(),
        None => writeln!(out, "{} {}", class.keyword, class.name).unwrap(),
    }
    writeln!(out, "{{").unwrap();
    writeln!(out, "public:").unwrap();
    for method in &class.methods {
        writeln!(out, "    {}", method.decl).unwrap();
    }
    if !class.methods.is_empty() && !class.nested.is_empty() {
        writeln!(out).unwrap();
    }
    for nested in &class.nested {
        writeln!(out, "    {nested}").unwrap();
    }
    writeln!(out, "}};").unwrap();
}

fn emit_tables(out: &mut String, class: &ClassDecl) {
    if class.is_forward {
        return;
    }
    let methods: Vec<_> = class.methods.iter().filter(|m| !m.is_static).collect();
    let meta: Vec<_> = class.methods.iter().filter(|m| m.is_static).collect();
    if !methods.is_empty() {
        writeln!(out, "static const IIGMethodEntry _iig_{}_methods[] = {{", class.name).unwrap();
        for method in &methods {
            writeln!(
                out,
                "    {{ \"{}\", 0x{:x}ull, {} }},",
                method.name, method.options, method.argc
            )
            .unwrap();
        }
        writeln!(out, "}};").unwrap();
    }
    if !meta.is_empty() {
        writeln!(out, "static const IIGMethodEntry _iig_{}_metaMethods[] = {{", class.name).unwrap();
        for method in &meta {
            writeln!(
                out,
                "    {{ \"{}\", 0x{:x}ull, {} }},",
                method.name, method.options, method.argc
            )
            .unwrap();
        }
        writeln!(out, "}};").unwrap();
    }
    let methods_ref = if methods.is_empty() {
        "nullptr".to_string()
    } else {
        format!("_iig_{}_methods", class.name)
    };
    let meta_ref = if meta.is_empty() {
        "nullptr".to_string()
    } else {
        format!("_iig_{}_metaMethods", class.name)
    };
    let base = class.base.clone().unwrap_or_else(|| "nullptr".to_string());
    writeln!(out, "static const IIGClassDescription _iig_{}_description = {{", class.name)
        .unwrap();
    writeln!(out, "    \"{}\",", class.name).unwrap();
    if base == "nullptr" {
        writeln!(out, "    nullptr,").unwrap();
    } else {
        writeln!(out, "    \"{base}\",").unwrap();
    }
    writeln!(out, "    {methods_ref}, {},", methods.len()).unwrap();
    writeln!(out, "    {meta_ref}, {},", meta.len()).unwrap();
    writeln!(out, "}};").unwrap();
}

fn emit_descriptor_types(out: &mut String) {
    writeln!(out, "#ifndef IIG_METHOD_DESCRIPTOR_DEFINED").unwrap();
    writeln!(out, "#define IIG_METHOD_DESCRIPTOR_DEFINED").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "enum IIGMethodOption : uint64_t {{").unwrap();
    for (name, value) in [
        ("IIG_METHOD_LOCAL", OPT_LOCAL),
        ("IIG_METHOD_LOCALONLY", OPT_LOCALONLY),
        ("IIG_METHOD_REMOTE", OPT_REMOTE),
        ("IIG_METHOD_LOCALHOST", OPT_LOCALHOST),
        ("IIG_METHOD_KERNEL", OPT_KERNEL),
        ("IIG_METHOD_NATIVE", OPT_NATIVE),
        ("IIG_METHOD_INVOKEREPLY", OPT_INVOKEREPLY),
        ("IIG_METHOD_REPLY", OPT_REPLY),
        ("IIG_METHOD_PORTMAKESEND", OPT_PORTMAKESEND),
        ("IIG_METHOD_PORTCOPYSEND", OPT_PORTCOPYSEND),
        ("IIG_METHOD_TARGET", OPT_TARGET),
    ] {
        writeln!(out, "    {name} = 0x{value:x}ull,").unwrap();
    }
    writeln!(out, "}};").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "struct IIGMethodEntry {{").unwrap();
    writeln!(out, "    const char * name;").unwrap();
    writeln!(out, "    uint64_t options;").unwrap();
    writeln!(out, "    uint32_t argumentCount;").unwrap();
    writeln!(out, "}};").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "struct IIGClassDescription {{").unwrap();
    writeln!(out, "    const char * name;").unwrap();
    writeln!(out, "    const char * superName;").unwrap();
    writeln!(out, "    const IIGMethodEntry * methods;").unwrap();
    writeln!(out, "    uint32_t methodCount;").unwrap();
    writeln!(out, "    const IIGMethodEntry * metaMethods;").unwrap();
    writeln!(out, "    uint32_t metaMethodCount;").unwrap();
    writeln!(out, "}};").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "#endif").unwrap();
    writeln!(out).unwrap();
}

pub fn header(stem: &str, unit: &Unit, class_to_stem: &BTreeMap<String, String>) -> String {
    let mut out = String::new();
    let guard = guard(stem);
    writeln!(out, "/* Generated by Tools/iig from DriverKit/{stem}.iig. Do not edit. */").unwrap();
    writeln!(out, "#ifndef {guard}").unwrap();
    writeln!(out, "#define {guard}").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "#include <stdint.h>").unwrap();
    writeln!(out, "#include <stddef.h>").unwrap();
    writeln!(out, "#include <DriverKit/IOReturn.h>").unwrap();

    let mut includes: Vec<String> = unit
        .includes
        .iter()
        .filter(|include| include.trim_end_matches(".iig") != format!("DriverKit/{stem}"))
        .map(|include| dependency_include(include))
        .collect();
    for class in &unit.classes {
        if class.is_forward {
            continue;
        }
        if let Some(base) = &class.base {
            if let Some(base_stem) = class_to_stem.get(base) {
                if base_stem != stem {
                    includes.push(format!("#include <DriverKit/{base_stem}.h>"));
                }
            }
        }
    }
    includes.sort();
    includes.dedup();
    if !includes.is_empty() {
        writeln!(out).unwrap();
        for include in &includes {
            writeln!(out, "{include}").unwrap();
        }
    }

    let mut forwards: Vec<String> = class_to_stem.keys().cloned().collect();
    for class in &unit.classes {
        if !forwards.contains(&class.name) {
            forwards.push(class.name.clone());
        }
    }
    forwards.sort();
    forwards.dedup();
    if !forwards.is_empty() {
        writeln!(out).unwrap();
        for name in &forwards {
            writeln!(out, "class {name};").unwrap();
        }
    }

    if !unit.defines.is_empty() {
        writeln!(out).unwrap();
        for (name, value) in &unit.defines {
            writeln!(out, "#define {name} {value}").unwrap();
        }
    }

    writeln!(out).unwrap();
    emit_descriptor_types(&mut out);

    for item in &unit.items {
        match item {
            Item::Free(text) => {
                writeln!(out, "{text}").unwrap();
                writeln!(out).unwrap();
            }
            Item::Class(class) if class.is_forward => {
                // The forward block above already declares every class name.
            }
            Item::Class(class) => {
                emit_class(&mut out, class);
                writeln!(out).unwrap();
            }
        }
    }

    let generated: Vec<&ClassDecl> = unit
        .items
        .iter()
        .filter_map(|item| match item {
            Item::Class(class) if !class.is_forward => Some(class),
            _ => None,
        })
        .collect();
    for class in &generated {
        emit_tables(&mut out, class);
        writeln!(out).unwrap();
    }

    writeln!(out, "#endif /* {guard} */").unwrap();
    out
}
