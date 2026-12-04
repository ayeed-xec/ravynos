// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Header emitter for the parsed IIG model.
//!
//! Each header is self-describing: it includes `DriverKit/IOReturn.h`, the
//! generated headers of its superclass chain, forward declarations for every
//! class in the input set, and an `OSClassDescription_<Class>` table built on
//! the `OSClassDescription` layout in `DriverKit/IORPC.h`.

use std::collections::BTreeMap;
use std::fmt::Write as _;

use crate::parse::{ClassDecl, Item, Unit};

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

/// The queue names a class registers, in first-use order.
fn queue_names(class: &ClassDecl) -> Vec<String> {
    let mut names: Vec<String> = Vec::new();
    for method in &class.methods {
        if let Some(name) = &method.queuename {
            if !names.contains(name) {
                names.push(name.clone());
            }
        }
    }
    names
}

/// A C string holding `OSClassDescription`'s length-prefixed string array.
fn string_array(names: &[String]) -> String {
    let mut out = String::from("\"\"");
    for name in names {
        write!(out, " \\\n    \"\\{:03o}{}\"", name.len(), name).unwrap();
    }
    out
}

fn emit_names_macro(out: &mut String, name: &str, names: &[String]) {
    writeln!(out, "#define {name} {}", string_array(names)).unwrap();
}

fn emit_tables(out: &mut String, class: &ClassDecl) {
    if class.is_forward || class.keyword != "class" {
        return;
    }
    let queues = queue_names(class);
    let ty = format!("OSClassDescription_{}_t", class.name);
    let object = format!("OSClassDescription_{}", class.name);
    let qnames = format!("{}_QueueNames", class.name);
    let mnames = format!("{}_MethodNames", class.name);
    let metanames = format!("{}MetaClass_MethodNames", class.name);
    let dnames = format!("{}_DispatchNames", class.name);

    writeln!(out, "#if !defined(KERNEL)").unwrap();
    emit_names_macro(out, &qnames, &queues);
    writeln!(out, "#define {mnames} \"\"").unwrap();
    writeln!(out, "#define {metanames} \"\"").unwrap();
    writeln!(out, "#define {dnames} \"\"").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "struct {ty}").unwrap();
    writeln!(out, "{{").unwrap();
    writeln!(out, "    OSClassDescription base;").unwrap();
    writeln!(out, "    uint64_t methodOptions[2 * 0];").unwrap();
    writeln!(out, "    uint64_t metaMethodOptions[2 * 0];").unwrap();
    writeln!(out, "    char queueNames[sizeof({qnames})];").unwrap();
    writeln!(out, "    char dispatchNames[sizeof({dnames})];").unwrap();
    writeln!(out, "    char methodNames[sizeof({mnames})];").unwrap();
    writeln!(out, "    char metaMethodNames[sizeof({metanames})];").unwrap();
    writeln!(out, "}};").unwrap();
    writeln!(out).unwrap();
    writeln!(out, "const struct {ty}").unwrap();
    writeln!(out, "{object} =").unwrap();
    writeln!(out, "{{").unwrap();
    writeln!(out, "    .base =").unwrap();
    writeln!(out, "    {{").unwrap();
    writeln!(out, "        .descriptionSize = sizeof({ty}),").unwrap();
    writeln!(out, "        .name = \"{}\",", class.name).unwrap();
    writeln!(
        out,
        "        .superName = \"{}\",",
        class.base.as_deref().unwrap_or("")
    )
    .unwrap();
    writeln!(out, "        .methodOptionsSize = 2 * sizeof(uint64_t) * 0,").unwrap();
    writeln!(
        out,
        "        .methodOptionsOffset = __builtin_offsetof(struct {ty}, methodOptions),"
    )
    .unwrap();
    writeln!(out, "        .metaMethodOptionsSize = 2 * sizeof(uint64_t) * 0,").unwrap();
    writeln!(
        out,
        "        .metaMethodOptionsOffset = __builtin_offsetof(struct {ty}, metaMethodOptions),"
    )
    .unwrap();
    writeln!(out, "        .queueNamesSize = sizeof({qnames}),").unwrap();
    writeln!(
        out,
        "        .queueNamesOffset = __builtin_offsetof(struct {ty}, queueNames),"
    )
    .unwrap();
    writeln!(out, "        .methodNamesSize = sizeof({mnames}),").unwrap();
    writeln!(
        out,
        "        .methodNamesOffset = __builtin_offsetof(struct {ty}, methodNames),"
    )
    .unwrap();
    writeln!(out, "        .metaMethodNamesSize = sizeof({metanames}),").unwrap();
    writeln!(
        out,
        "        .metaMethodNamesOffset = __builtin_offsetof(struct {ty}, metaMethodNames),"
    )
    .unwrap();
    writeln!(out, "        .flags = 0 * kOSClassCanRemote,").unwrap();
    writeln!(out, "        .resv1 = {{ 0 }},").unwrap();
    writeln!(out, "    }},").unwrap();
    writeln!(out, "    .methodOptions = {{ }},").unwrap();
    writeln!(out, "    .metaMethodOptions = {{ }},").unwrap();
    writeln!(out, "    .queueNames = {qnames},").unwrap();
    writeln!(out, "    .dispatchNames = {dnames},").unwrap();
    writeln!(out, "    .methodNames = {mnames},").unwrap();
    writeln!(out, "    .metaMethodNames = {metanames},").unwrap();
    writeln!(out, "}};").unwrap();
    writeln!(out, "#endif /* !KERNEL */").unwrap();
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
    writeln!(out, "#include <DriverKit/IORPC.h>").unwrap();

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

#[cfg(test)]
mod tests {
    use super::*;
    use crate::parse::parse_unit;

    #[test]
    fn description_table_mirrors_osclassdescription() {
        let unit = parse_unit(
            "class OSObject : public OSMetaClassBase {\n\
             \x20   virtual void free() LOCALONLY;\n\
             };\n",
            "OSObject",
        )
        .unwrap();
        let header = header("OSObject", &unit, &BTreeMap::new());
        assert!(header.contains("struct OSClassDescription_OSObject_t"));
        assert!(header.contains("    OSClassDescription base;"));
        assert!(header.contains(".descriptionSize = sizeof(OSClassDescription_OSObject_t),"));
        assert!(header.contains(
            ".methodOptionsOffset = __builtin_offsetof(struct OSClassDescription_OSObject_t, \
             methodOptions),"
        ));
        assert!(header.contains(".superName = \"OSMetaClassBase\","));
        assert!(header.contains(".queueNamesSize = sizeof(OSObject_QueueNames),"));
    }

    #[test]
    fn queuename_is_part_of_the_string_array() {
        let unit = parse_unit(
            "class A {\n\
             \x20   virtual void go() LOCAL QUEUENAME(MyQueue);\n\
             };\n",
            "A",
        )
        .unwrap();
        let header = header("A", &unit, &BTreeMap::new());
        assert!(header.contains("#define A_QueueNames \"\" \\\n    \"\\007MyQueue\""));
    }
}
