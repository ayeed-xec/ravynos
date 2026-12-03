// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Parser for the IIG dialect of C++ used by `Kernel/xnu/iokit/DriverKit`.
//!
//! IIG files are ordinary C++ headers annotated with attributes (`KERNEL`,
//! `LOCAL`, `TYPE(p)`, `EXTENDS(cls)`, ...) and wrapped in preprocessor
//! conditionals for the kernel/user split. Only declarations matter to the
//! generator: the preprocessor material is dropped except for `.iig` include
//! edges and simple constant `#define`s (array bounds such as
//! `kIOUserServrMaxPanicReasonLength`).

use std::collections::{BTreeMap, BTreeSet};

/// One parsed `.iig` file.
pub struct Unit {
    pub includes: Vec<String>,
    pub defines: Vec<(String, String)>,
    pub items: Vec<Item>,
    pub classes: Vec<ClassDecl>,
}

pub enum Item {
    Class(ClassDecl),
    Free(String),
}

pub struct ClassDecl {
    pub keyword: String,
    pub name: String,
    pub base: Option<String>,
    pub methods: Vec<Method>,
    pub nested: Vec<String>,
    pub raw_body: Option<String>,
    pub is_forward: bool,
}

#[allow(dead_code)]
pub struct Method {
    pub decl: String,
    pub name: String,
    pub argc: u32,
    pub options: u64,
    pub queuename: Option<String>,
}

pub const OPT_LOCAL: u64 = 1 << 0;
pub const OPT_LOCALONLY: u64 = 1 << 1;
pub const OPT_REMOTE: u64 = 1 << 2;
pub const OPT_LOCALHOST: u64 = 1 << 3;
pub const OPT_KERNEL: u64 = 1 << 4;
pub const OPT_NATIVE: u64 = 1 << 5;
pub const OPT_INVOKEREPLY: u64 = 1 << 6;
pub const OPT_REPLY: u64 = 1 << 7;
pub const OPT_PORTMAKESEND: u64 = 1 << 8;
pub const OPT_PORTCOPYSEND: u64 = 1 << 9;
pub const OPT_TARGET: u64 = 1 << 10;

const ATTR_WORDS: &[&str] = &[
    "KERNEL",
    "NATIVE",
    "LOCAL",
    "LOCALONLY",
    "REMOTE",
    "LOCALHOST",
    "INVOKEREPLY",
    "REPLY",
    "PORTMAKESEND",
    "PORTCOPYSEND",
    "TARGET",
    "override",
    "final",
    "ARRAY",
    "TYPE",
    "QUEUENAME",
    "EXTENDS",
    "__attribute__",
];

fn is_attr_word(word: &str) -> bool {
    ATTR_WORDS.contains(&word)
        || word.starts_with("IIG_")
        || word.starts_with("DRIVERKIT_")
        || word.starts_with("LIBKERN_")
        || word.starts_with("__IIG")
}

fn strip_comments(src: &str) -> String {
    let bytes = src.as_bytes();
    let mut out = String::with_capacity(src.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'/' && i + 1 < bytes.len() && bytes[i + 1] == b'/' {
            while i < bytes.len() && bytes[i] != b'\n' {
                out.push(' ');
                i += 1;
            }
        } else if bytes[i] == b'/' && i + 1 < bytes.len() && bytes[i + 1] == b'*' {
            out.push(' ');
            out.push(' ');
            i += 2;
            while i < bytes.len() {
                if bytes[i] == b'*' && i + 1 < bytes.len() && bytes[i + 1] == b'/' {
                    out.push(' ');
                    out.push(' ');
                    i += 2;
                    break;
                }
                out.push(if bytes[i] == b'\n' { '\n' } else { ' ' });
                i += 1;
            }
        } else {
            out.push(bytes[i] as char);
            i += 1;
        }
    }
    out
}

fn strip_attrs(src: &str) -> String {
    let bytes = src.as_bytes();
    let mut out = String::with_capacity(src.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i].is_ascii_alphabetic() || bytes[i] == b'_' {
            let start = i;
            while i < bytes.len() && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
                i += 1;
            }
            let word = &src[start..i];
            if is_attr_word(word) {
                let mut j = i;
                while j < bytes.len() && bytes[j].is_ascii_whitespace() {
                    j += 1;
                }
                if j < bytes.len() && bytes[j] == b'(' {
                    if let Some(close) = find_matching(src, j, b'(', b')') {
                        i = close + 1;
                    }
                }
            } else {
                out.push_str(word);
            }
        } else {
            out.push(bytes[i] as char);
            i += 1;
        }
    }
    out
}

fn extract_extends(head: &str) -> Option<String> {
    let start = head.find("EXTENDS")?;
    let open = head[start..].find('(')? + start;
    let close = find_matching(head, open, b'(', b')')?;
    let inner = head[open + 1..close].trim();
    if inner.is_empty() {
        None
    } else {
        Some(inner.to_string())
    }
}

fn find_matching(src: &str, open_idx: usize, open: u8, close: u8) -> Option<usize> {
    let bytes = src.as_bytes();
    let mut depth = 0usize;
    let mut i = open_idx;
    while i < bytes.len() {
        match bytes[i] {
            b'\'' | b'"' => {
                let quote = bytes[i];
                i += 1;
                while i < bytes.len() && bytes[i] != quote {
                    if bytes[i] == b'\\' {
                        i += 1;
                    }
                    i += 1;
                }
            }
            b if b == open => depth += 1,
            b if b == close => {
                depth -= 1;
                if depth == 0 {
                    return Some(i);
                }
            }
            _ => {}
        }
        i += 1;
    }
    None
}

fn normalize(src: &str) -> String {
    src.split_whitespace().collect::<Vec<_>>().join(" ")
}

fn first_word(src: &str) -> &str {
    src.split_whitespace().next().unwrap_or("")
}

fn identifier_after(src: &str) -> Option<String> {
    let bytes = src.as_bytes();
    let mut i = 0;
    while i < bytes.len() && !(bytes[i].is_ascii_alphabetic() || bytes[i] == b'_') {
        i += 1;
    }
    if i >= bytes.len() {
        return None;
    }
    let start = i;
    while i < bytes.len() && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
        i += 1;
    }
    Some(src[start..i].to_string())
}

fn split_top_level(src: &str, sep: char) -> Vec<String> {
    let mut parts = Vec::new();
    let mut current = String::new();
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut angle = 0i32;
    let mut chars = src.chars().peekable();
    while let Some(ch) = chars.next() {
        match ch {
            '(' => {
                paren += 1;
                current.push(ch);
            }
            ')' => {
                paren -= 1;
                current.push(ch);
            }
            '[' => {
                bracket += 1;
                current.push(ch);
            }
            ']' => {
                bracket -= 1;
                current.push(ch);
            }
            '{' => {
                brace += 1;
                current.push(ch);
            }
            '}' => {
                brace -= 1;
                current.push(ch);
            }
            '<' => {
                angle += 1;
                current.push(ch);
            }
            '>' => {
                angle -= 1;
                current.push(ch);
            }
            c if c == sep && paren == 0 && bracket == 0 && brace == 0 && angle == 0 => {
                parts.push(current.clone());
                current.clear();
            }
            _ => current.push(ch),
        }
    }
    if !current.trim().is_empty() || !parts.is_empty() {
        parts.push(current);
    }
    parts
}

fn option_flags(src: &str) -> u64 {
    let mut flags = 0;
    let mut i = 0;
    let bytes = src.as_bytes();
    while i < bytes.len() {
        if bytes[i].is_ascii_alphabetic() || bytes[i] == b'_' {
            let start = i;
            while i < bytes.len() && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
                i += 1;
            }
            flags |= match &src[start..i] {
                "LOCAL" => OPT_LOCAL,
                "LOCALONLY" => OPT_LOCALONLY,
                "REMOTE" => OPT_REMOTE,
                "LOCALHOST" => OPT_LOCALHOST,
                "KERNEL" => OPT_KERNEL,
                "NATIVE" => OPT_NATIVE,
                "INVOKEREPLY" => OPT_INVOKEREPLY,
                "REPLY" => OPT_REPLY,
                "PORTMAKESEND" => OPT_PORTMAKESEND,
                "PORTCOPYSEND" => OPT_PORTCOPYSEND,
                "TARGET" => OPT_TARGET,
                _ => 0,
            };
        } else {
            i += 1;
        }
    }
    flags
}

fn queuename(src: &str) -> Option<String> {
    let bytes = src.as_bytes();
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i].is_ascii_alphabetic() || bytes[i] == b'_' {
            let start = i;
            while i < bytes.len() && (bytes[i].is_ascii_alphanumeric() || bytes[i] == b'_') {
                i += 1;
            }
            if &src[start..i] == "QUEUENAME" {
                let rest = src[i..].trim_start();
                if let Some(inner) = rest.strip_prefix('(') {
                    if let Some(close) = inner.find(')') {
                        let name = inner[..close].trim();
                        if !name.is_empty() {
                            return Some(name.to_string());
                        }
                    }
                }
            }
        } else {
            i += 1;
        }
    }
    None
}

fn parse_method(class: &str, chunk: &str) -> Result<Option<Method>, String> {
    let text = chunk.trim();
    // An access specifier can share the chunk when a member follows it without
    // an intervening ';'.
    let text = match text
        .strip_prefix("public:")
        .or_else(|| text.strip_prefix("private:"))
        .or_else(|| text.strip_prefix("protected:"))
    {
        Some(rest) => rest.trim(),
        None => text,
    };
    if text.is_empty() || text.ends_with(':') {
        return Ok(None);
    }
    if text.starts_with("typedef")
        || text.starts_with("using")
        || text.starts_with("enum")
        || text.starts_with("struct")
        || text.starts_with("class")
        || text.starts_with("friend")
    {
        return Ok(None);
    }

    let open = text
        .find('(')
        .ok_or_else(|| format!("class {class}: method declaration without '(': {text}"))?;
    let prefix = text[..open].trim_end();
    let name_start = prefix
        .rfind(|c: char| !(c.is_ascii_alphanumeric() || c == '_'))
        .map(|idx| idx + 1)
        .unwrap_or(0);
    let name = prefix[name_start..].trim();
    if name.is_empty() {
        return Err(format!("class {class}: method declaration without a name: {text}"));
    }
    let close = find_matching(text, open, b'(', b')')
        .ok_or_else(|| format!("class {class}: unbalanced '(' in {text}"))?;
    let args_raw = &text[open + 1..close];
    let args: Vec<String> = split_top_level(args_raw, ',')
        .into_iter()
        .map(|arg| normalize(&strip_attrs(&arg)))
        .filter(|arg| !arg.is_empty() && arg != "void")
        .collect();

    // Only the text before the name is the return type: the name is often on
    // its own line, and joining every word before '(' put it in the type.
    let returns_src = strip_attrs(prefix[..name_start].trim());
    let mut is_static = false;
    let mut is_virtual = false;
    let mut return_words: Vec<String> = Vec::new();
    for word in returns_src.split_whitespace() {
        match word {
            "static" => is_static = true,
            "virtual" => is_virtual = true,
            "inline" | "explicit" | "constexpr" => {}
            _ => return_words.push(word.to_string()),
        }
    }
    if return_words.is_empty() {
        return Err(format!("class {class}: method {name} has no return type"));
    }
    let returns = return_words.join(" ");

    let suffix = strip_attrs(&text[close + 1..]);
    let mut quals = String::new();
    if suffix.split_whitespace().any(|word| word == "const") {
        quals.push_str(" const");
    }
    if suffix.contains("= 0") {
        quals.push_str(" = 0");
    }

    let keyword = if is_static {
        "static "
    } else if is_virtual {
        "virtual "
    } else {
        ""
    };
    let decl = format!(
        "{keyword}{returns} {name}({}){quals};",
        args.join(", ")
    );
    Ok(Some(Method {
        decl,
        name: name.to_string(),
        argc: args.len() as u32,
        options: option_flags(text),
        queuename: queuename(text),
    }))
}

fn parse_class_body(class: &str, body: &str) -> Result<(Vec<Method>, Vec<String>), String> {
    let bytes = body.as_bytes();
    let mut methods = Vec::new();
    let mut nested = Vec::new();
    let mut start = 0;
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            b'(' => paren += 1,
            b')' => paren -= 1,
            b'[' => bracket += 1,
            b']' => bracket -= 1,
            b'{' => brace += 1,
            b'}' => brace -= 1,
            b';' if paren == 0 && bracket == 0 && brace == 0 => {
                let chunk = &body[start..i];
                if chunk.contains('{') || chunk.trim_start().starts_with("enum") {
                    nested.push(normalize(&format!("{};", strip_attrs(chunk))));
                } else if let Some(method) = parse_method(class, chunk)? {
                    methods.push(method);
                }
                start = i + 1;
            }
            _ => {}
        }
        i += 1;
    }
    if paren != 0 || brace != 0 || bracket != 0 {
        return Err(format!("class {class}: unbalanced delimiters in body"));
    }
    if !body[start..].trim().is_empty() {
        return Err(format!(
            "class {class}: unterminated declaration: {}",
            normalize(&body[start..])
        ));
    }
    Ok((methods, nested))
}

fn parse_class(head: &str, body: &str) -> Result<ClassDecl, String> {
    let extends = extract_extends(head);
    let cleaned = strip_attrs(head);
    let normalized = normalize(&cleaned);
    let keyword = first_word(&normalized).to_string();
    if !matches!(keyword.as_str(), "class" | "struct" | "union") {
        return Err(format!("not a class declaration: {normalized}"));
    }
    let rest = normalized[keyword.len()..].trim();
    let name = identifier_after(rest)
        .ok_or_else(|| format!("class declaration without a name: {normalized}"))?;

    let mut base = extends;
    if let Some(colon) = rest.find(':') {
        let after = rest[colon + 1..].trim();
        let mut words = after.split_whitespace().filter(|word| {
            !matches!(*word, "public" | "private" | "protected" | "virtual" | "final")
        });
        if let Some(first) = words.next() {
            base = Some(first.trim_end_matches(',').to_string());
        }
    }

    let (methods, nested) = if keyword == "class" {
        parse_class_body(&name, body)?
    } else {
        (Vec::new(), Vec::new())
    };
    let raw_body = if keyword == "class" {
        None
    } else {
        Some(normalize(body))
    };
    Ok(ClassDecl {
        keyword,
        name,
        base,
        methods,
        nested,
        raw_body,
        is_forward: false,
    })
}

fn parse_forward(head: &str) -> Result<ClassDecl, String> {
    let cleaned = normalize(&strip_attrs(head));
    let keyword = first_word(&cleaned).to_string();
    let raise = |msg: &str| format!("{msg}: {cleaned}");
    let rest = cleaned[keyword.len()..].trim();
    let name = identifier_after(rest).ok_or_else(|| raise("forward declaration without a name"))?;
    Ok(ClassDecl {
        keyword,
        name,
        base: None,
        methods: Vec::new(),
        nested: Vec::new(),
        raw_body: None,
        is_forward: true,
    })
}

fn truncate(src: &str) -> String {
    let text = normalize(src);
    if text.len() > 100 {
        format!("{}...", &text[..100])
    } else {
        text
    }
}

/// One `#if` level: whether the enclosing text is live and whether an arm of
/// this conditional has already been taken.
struct Cond {
    parent: bool,
    taken: bool,
}

fn directive<'a>(text: &'a str, name: &str) -> Option<&'a str> {
    let rest = text.strip_prefix('#')?.trim_start().strip_prefix(name)?;
    if rest.is_empty() || rest.starts_with(char::is_whitespace) {
        Some(rest.trim())
    } else {
        None
    }
}

fn split_top<'a>(text: &'a str, op: &str) -> Option<(&'a str, &'a str)> {
    let bytes = text.as_bytes();
    let mut depth = 0i32;
    for i in 0..bytes.len() {
        let Some(rest) = text.get(i..) else { continue };
        if depth == 0 && rest.starts_with(op) {
            return Some((&text[..i], &text[i + op.len()..]));
        }
        match bytes[i] {
            b'(' => depth += 1,
            b')' => depth -= 1,
            _ => {}
        }
    }
    None
}

fn outer_wraps(text: &str) -> bool {
    let mut depth = 0i32;
    for (i, ch) in text.char_indices() {
        match ch {
            '(' => depth += 1,
            ')' => {
                depth -= 1;
                if depth == 0 {
                    return i == text.len() - 1;
                }
            }
            _ => {}
        }
    }
    false
}

/// The value of one `#if` operand: an integer literal, or a macro (unknown
/// macros are 0, as the C preprocessor has it).
fn atom_value(text: &str, env: &BTreeMap<String, i64>) -> i64 {
    let word = text
        .trim()
        .trim_end_matches(|c: char| matches!(c, 'u' | 'U' | 'l' | 'L'));
    if let Some(hex) = word.strip_prefix("0x").or_else(|| word.strip_prefix("0X")) {
        return i64::from_str_radix(hex, 16).unwrap_or(0);
    }
    if let Ok(value) = word.parse::<i64>() {
        return value;
    }
    *env.get(word).unwrap_or(&0)
}

/// Evaluate the small expression subset the IIG files use: `defined`, `!`,
/// `&&`, `||`, `==`, `!=`, parentheses and integer or macro operands.
fn eval_cond(expr: &str, env: &BTreeMap<String, i64>) -> bool {
    let text = expr.trim();
    if text.is_empty() {
        return false;
    }
    if text.starts_with('(') && text.ends_with(')') && outer_wraps(text) {
        return eval_cond(&text[1..text.len() - 1], env);
    }
    if let Some((left, right)) = split_top(text, "||") {
        return eval_cond(left, env) || eval_cond(right, env);
    }
    if let Some((left, right)) = split_top(text, "&&") {
        return eval_cond(left, env) && eval_cond(right, env);
    }
    if let Some(rest) = text.strip_prefix('!') {
        return !eval_cond(rest, env);
    }
    if let Some(rest) = text.strip_prefix("defined") {
        let name = rest.trim().trim_start_matches('(').trim_end_matches(')').trim();
        return env.contains_key(name);
    }
    for op in ["==", "!="] {
        if let Some((left, right)) = split_top(text, op) {
            let (a, b) = (atom_value(left, env), atom_value(right, env));
            return if op == "==" { a == b } else { a != b };
        }
    }
    atom_value(text, env) != 0
}

fn enter(conds: &mut Vec<Cond>, active: &mut bool, cond: bool) {
    let parent = *active;
    let live = parent && cond;
    conds.push(Cond { parent, taken: live });
    *active = live;
}

fn flip(conds: &mut Vec<Cond>, active: &mut bool, cond: bool) {
    if let Some(top) = conds.last_mut() {
        let live = top.parent && !top.taken && cond;
        top.taken = top.taken || live;
        *active = live;
    }
}

fn preprocess(source: &str) -> (String, Vec<String>, Vec<(String, String)>) {
    let stripped = strip_comments(source);
    let mut body = String::new();
    let mut includes = Vec::new();
    let mut define_names = BTreeSet::new();
    let mut defines = Vec::new();
    // The generator builds the user-side headers: `__IIG` is on and `KERNEL`,
    // `__DOCUMENTATION__` and `DRIVERKIT_PRIVATE` are off, as in the DriverKit
    // Makefile's invocation.
    let mut env: BTreeMap<String, i64> = BTreeMap::new();
    env.insert("__IIG".to_string(), 1);
    env.insert("XNU_PLATFORM_DriverKit".to_string(), 1);
    let mut conds: Vec<Cond> = Vec::new();
    let mut active = true;
    let mut in_impl = false;
    let mut skip_continuation = false;
    for line in stripped.lines() {
        let text = line.trim();
        if skip_continuation {
            skip_continuation = text.ends_with('\\');
            continue;
        }
        if in_impl {
            if text.starts_with("@iig end") {
                in_impl = false;
            }
            continue;
        }
        if text.starts_with("@iig implementation") {
            in_impl = true;
            continue;
        }
        if let Some(rest) = directive(text, "ifdef") {
            enter(&mut conds, &mut active, env.contains_key(rest));
            continue;
        }
        if let Some(rest) = directive(text, "ifndef") {
            enter(&mut conds, &mut active, !env.contains_key(rest));
            continue;
        }
        if let Some(rest) = directive(text, "if") {
            enter(&mut conds, &mut active, eval_cond(rest, &env));
            continue;
        }
        if let Some(rest) = directive(text, "elif") {
            flip(&mut conds, &mut active, eval_cond(rest, &env));
            continue;
        }
        if directive(text, "else").is_some() {
            flip(&mut conds, &mut active, true);
            continue;
        }
        if directive(text, "endif").is_some() {
            if let Some(top) = conds.pop() {
                active = top.parent;
            }
            continue;
        }
        if !active {
            if text.ends_with('\\') {
                skip_continuation = true;
            }
            continue;
        }
        if text.starts_with('#') {
            if text.starts_with("#include") {
                if let (Some(open), Some(close)) = (text.find('<'), text.find('>')) {
                    let name = &text[open + 1..close];
                    if name.ends_with(".iig") {
                        includes.push(name.to_string());
                    }
                }
            } else if text.starts_with("#define") {
                if text.ends_with('\\') {
                    skip_continuation = true;
                } else {
                    let rest = text["#define".len()..].trim();
                    let (name, value) = match rest.split_once(char::is_whitespace) {
                        Some((name, value)) => (name, value.trim()),
                        None => (rest, ""),
                    };
                    let number = if value.is_empty() { 1 } else { atom_value(value, &env) };
                    env.insert(name.to_string(), number);
                    let printable = !value.is_empty()
                        && !value.contains("##")
                        && !value.contains('(')
                        && !name.starts_with('_')
                        && !is_attr_word(name)
                        && !matches!(name, "DEFN" | "IMPL" | "KERNEL" | "NATIVE");
                    if printable && define_names.insert(name.to_string()) {
                        defines.push((name.to_string(), value.to_string()));
                    }
                }
            } else if let Some(rest) = directive(text, "undef") {
                env.remove(rest);
            } else if text.ends_with('\\') {
                skip_continuation = true;
            }
            continue;
        }
        body.push_str(line);
        body.push('\n');
    }
    (body, includes, defines)
}

pub fn parse_unit(source: &str, stem: &str) -> Result<Unit, String> {
    let (body, includes, defines) = preprocess(source);
    let bytes = body.as_bytes();
    let mut items = Vec::new();
    let mut classes = Vec::new();
    let mut i = 0;
    while i < bytes.len() {
        while i < bytes.len() && bytes[i].is_ascii_whitespace() {
            i += 1;
        }
        if i >= bytes.len() {
            break;
        }
        let start = i;
        let mut paren = 0i32;
        let mut bracket = 0i32;
        let mut j = i;
        let mut terminator = None;
        while j < bytes.len() {
            match bytes[j] {
                b'(' => paren += 1,
                b')' => {
                    paren -= 1;
                    if paren < 0 {
                        return Err(format!(
                            "{stem}: unbalanced ')' near {}",
                            truncate(&body[start..])
                        ));
                    }
                }
                b'[' => bracket += 1,
                b']' => {
                    bracket -= 1;
                    if bracket < 0 {
                        return Err(format!("{stem}: unbalanced ']' near {}", truncate(&body[start..])));
                    }
                }
                b';' if paren == 0 && bracket == 0 => {
                    terminator = Some((j, false));
                    break;
                }
                b'{' if paren == 0 && bracket == 0 => {
                    terminator = Some((j, true));
                    break;
                }
                b'}' if paren == 0 && bracket == 0 => {
                    return Err(format!("{stem}: unbalanced '}}' near {}", truncate(&body[start..])));
                }
                _ => {}
            }
            j += 1;
        }
        let (at, block) = terminator.ok_or_else(|| {
            format!("{stem}: declaration is not terminated: {}", truncate(&body[start..]))
        })?;
        let head = body[start..at].trim();
        if block {
            let close = find_matching(&body, at, b'{', b'}')
                .ok_or_else(|| format!("{stem}: unbalanced '{{' near {}", truncate(head)))?;
            let inner = &body[at + 1..close];
            let cleaned = normalize(&strip_attrs(head));
            let keyword = first_word(&cleaned);
            match keyword {
                "class" | "struct" | "union" => {
                    let class = parse_class(head, inner)?;
                    classes.push(ClassDecl {
                        keyword: class.keyword.clone(),
                        name: class.name.clone(),
                        base: class.base.clone(),
                        methods: Vec::new(),
                        nested: Vec::new(),
                        raw_body: None,
                        is_forward: false,
                    });
                    items.push(Item::Class(class));
                }
                _ if cleaned.starts_with("typedef") || keyword == "enum" || keyword == "namespace" => {
                    // The terminator is skipped when the block closes, so the
                    // statement is completed here.
                    let text = format!("{cleaned} {{{}}};", normalize(inner));
                    items.push(Item::Free(text));
                }
                _ if head.contains(')') => {
                    // An out-of-line function body does not belong in a header.
                }
                _ => {
                    return Err(format!(
                        "{stem}: unrecognised block declaration: {}",
                        truncate(head)
                    ));
                }
            }
            let mut next = close + 1;
            while next < bytes.len() && bytes[next].is_ascii_whitespace() {
                next += 1;
            }
            if next < bytes.len() && bytes[next] == b';' {
                next += 1;
            }
            i = next;
        } else {
            let statement = &body[start..=at];
            let cleaned = normalize(&strip_attrs(statement));
            let keyword = first_word(&cleaned);
            if cleaned.is_empty() || cleaned == ";" {
                // Nothing to emit.
            } else if matches!(keyword, "class" | "struct" | "union") {
                let class = parse_forward(head)?;
                classes.push(ClassDecl {
                    keyword: class.keyword.clone(),
                    name: class.name.clone(),
                    base: None,
                    methods: Vec::new(),
                    nested: Vec::new(),
                    raw_body: None,
                    is_forward: true,
                });
                items.push(Item::Class(class));
            } else if keyword == "typedef"
                || keyword == "using"
                || keyword == "enum"
                || keyword == "struct"
            {
                items.push(Item::Free(cleaned));
            } else {
                return Err(format!(
                    "{stem}: unrecognised top-level declaration: {}",
                    truncate(&cleaned)
                ));
            }
            i = at + 1;
        }
    }
    Ok(Unit {
        includes,
        defines,
        items,
        classes,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn false_branch_is_dropped() {
        let (body, _, _) =
            preprocess("#if __IIG\nclass A;\n#else\nclass B;\n#endif\n#if !__IIG\nclass C;\n#endif\n");
        assert!(body.contains("class A;"));
        assert!(!body.contains("class B;"));
        assert!(!body.contains("class C;"));
    }

    #[test]
    fn nested_else_branches_keep_the_taken_arm() {
        let (body, _, _) = preprocess(
            "#if __IIG\n#if KERNEL\nclass K;\n#elif __IIG\nclass L;\n#else\nclass M;\n#endif\n#endif\n",
        );
        assert!(body.contains("class L;"));
        assert!(!body.contains("class K;"));
        assert!(!body.contains("class M;"));
    }

    #[test]
    fn method_name_is_not_part_of_the_return_type() {
        let method = parse_method("OSObject", "virtual const OSMetaClass *\n\tgetMetaClass() const")
            .unwrap()
            .unwrap();
        assert_eq!(method.name, "getMetaClass");
        assert!(method.decl.contains("const OSMetaClass * getMetaClass()"));
        assert!(!method.decl.contains("getMetaClass getMetaClass"));
    }

    #[test]
    fn access_specifier_is_not_part_of_a_method() {
        let method = parse_method("OSObject", "public:\n\tvirtual bool\n\tinit()")
            .unwrap()
            .unwrap();
        assert_eq!(method.name, "init");
        assert_eq!(method.decl, "virtual bool init();");
    }
}
