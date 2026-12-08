// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

//! Compile edges (WP1.5): XNU's sources, its include roots and the flags
//! `makedefs/MakeInc.cmd` gives each file. The hook plans the object at
//! `<out>/obj/<source relative to out>.o` (S01) and rv's `cc` rule builds it.
//!
//! One component at a time. `libkern` is first because its sources need
//! nothing from the SDK's kernel include root; `osfmk` reaches
//! `thread_urgency_t` (`osfmk/kern/machine.h:130`) and `CPMU_PMC_COUNT`
//! (`osfmk/arm64/cpc_arm64.h:48`) first, which GAP-69 names, and planning an
//! edge that cannot build is what the hook refuses to do.
//!
//! The selection is `conf/files` and `conf/files.<machine>` (`read_files`,
//! `SETUP/config/mkmakefile.c:281`): an entry is taken when it says
//! `standard`, and skipped when it says `optional` (no option table is read
//! here yet) or when the file is not in the tree — that is what the prune list
//! leaves behind, and `libkern/kxld/WKdm*.c` are named holes, not flags.
//!
//! The include order is `MakeInc.def:1224-1240`: `INCFLAGS_LOCAL` (the
//! component's config directory), `INCFLAGS_GEN` (`-I<src>/<comp>` and
//! `-I<out>/EXPORT_HDRS/<comp>`), `INCFLAGS_IMPORT` (every other component's
//! export directory), `INCFLAGS_EXTERN` (`-I<src>/EXTERNAL_HEADERS`) and
//! `INCFLAGS_MAKEFILE`. Three roots are not in that list and are measured
//! needs: `-I<out>` answers `<mach/task.h>` with the mig output, `-I<src>/bsd`
//! answers `<machine/types.h>` with `bsd/machine/types.h` before
//! `osfmk/libsa/machine`'s boot copy can be found, and
//! `-I<src>/../libcc_kext/include` answers every `<corecrypto/...>` the kernel
//! includes: Apple's corecrypto files are pruned from the vendored tree
//! (`VENDORS`), so libcc_kext's headers are the only declaration of that
//! interface the kernel can see (ADR-12, proved by
//! `the_libcc_kext_root_is_the_corecrypto_interface`). The defines are `DEFINES`
//! (`MakeInc.def:157`) and the arch list (`MakeInc.def:432`, `:471`), minus
//! the ones whose value is a make variable this step does not resolve.

use crate::Compile;
use serde::Deserialize;
use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};

/// The components whose compile edges this step plans. Every component the
/// tree carries a `conf/files` for is selected, in `COMPONENT_LIST` order; the
/// plan then emits one edge per source its config-selected file lists name.
/// The whole-tree build still ends with the one documented `E-NOT-BUILT` (exit
/// 3, `Tools/ci/gates.sh:158`) when a compile edge fails on a missing header,
/// but the edges are real and the failures are ordinary compile errors.
pub const COMPONENTS: &[&str] = &[
    "osfmk", "bsd", "libkern", "iokit", "pexpert", "libsa", "security", "san",
];

/// `COMPONENT_LIST` (`MakeInc.def:78`), the components whose exported headers
/// are on every compile's include path.
pub const IMPORTED: &[&str] = &[
    "osfmk", "bsd", "libkern", "iokit", "pexpert", "libsa", "security", "san",
];

/// `DEFINES` (`MakeInc.def:157`), without `-Dvolatile=__volatile` (a make
/// variable the shell would eat) and without the `$(...)` entries, which name
/// build state this step does not compute.
const DEFINES: &[&str] = &[
    "-DAPPLE",
    "-DKERNEL",
    "-DKERNEL_PRIVATE",
    "-DXNU_KERNEL_PRIVATE",
    "-DPRIVATE",
    "-D__MACHO__=1",
    "-DXNU_KERN_EVENT_DATA_IS_VLA",
];

/// `CFLAGS_ARM64` (`MakeInc.def:471`), without `-DVM_KERNEL_LINK_ADDRESS` and
/// the `$(ARM64_EXTRA_BUILD_FLAGS)` / `$(CFLAGS_KERNEL)` expansions.
const ARM64_DEFINES: &[&str] = &[
    "-Darm64",
    "-DARM64",
    "-D__ARM64__",
    "-DLP64",
    "-DPAGE_SIZE_FIXED",
    "-D__API__=v4",
];

/// The x86_64 counterpart, `CFLAGS_X86_64` (`MakeInc.def:432`).
const X86_64_DEFINES: &[&str] = &["-Dx86_64", "-DX86_64", "-D__X86_64__", "-DLP64"];

pub(crate) fn machine(target: &str) -> &str {
    target.split('-').next().unwrap_or(target)
}

/// The language id rv's `hook.rs:299` maps to a rule, by extension.
fn language(source: &Path) -> Option<&'static str> {
    Some(match source.extension()?.to_str()? {
        "c" => "c",
        "cc" | "cpp" | "cxx" => "c++",
        "m" => "objective-c",
        "mm" => "objective-c++",
        "S" => "assembler-with-cpp",
        "s" => "assembler",
        _ => return None,
    })
}

/// The `CFLAGS+=` line of a component's `conf/Makefile.template`, split into
/// words: the force-include and the per-component private define live there
/// (`libkern/conf/Makefile.template:19`). `bsd` and `iokit` write the same
/// line across backslash continuations, so a logical line is gathered before
/// it is split.
fn template_flags(conf: &Path) -> Result<Vec<String>, String> {
    let path = conf.join("Makefile.template");
    let text = std::fs::read_to_string(&path)
        .map_err(|e| format!("E-HOOK-COMPILE: cannot read {}: {e}", path.display()))?;
    for joined in logical_lines(&text) {
        let Some(rest) = joined.trim_end().strip_prefix("CFLAGS+=") else {
            continue;
        };
        if !rest.contains("meta_features.h") {
            continue;
        }
        return Ok(rest.split_whitespace().map(String::from).collect());
    }
    Err(format!(
        "E-HOOK-COMPILE: {} has no CFLAGS+= with meta_features.h",
        path.display()
    ))
}

/// `INCFLAGS_MAKEFILE` (`security/conf/Makefile.template:25`), with
/// `$(SOURCE)` expanded to the component's own directory and its trailing
/// separator (`MakeInc.dir:51`): `osfmk`'s `-I$(SOURCE)libsa` names
/// `osfmk/libsa/`, not `osfmklibsa`. A template that writes `$(SOURCE)/x`
/// keeps one separator. `security` reaches `<bsd/bsm/audit.h>` through this
/// line, from the source root rather than an export directory, which is why
/// `IMPORTED` alone does not answer it.
fn template_includes(src: &Path, component: &str) -> Vec<String> {
    let conf = src.join(component).join("conf").join("Makefile.template");
    let Ok(text) = std::fs::read_to_string(&conf) else {
        return Vec::new();
    };
    for joined in logical_lines(&text) {
        let Some(rest) = joined.trim_end().strip_prefix("INCFLAGS_MAKEFILE") else {
            continue;
        };
        let Some(rest) = rest.trim_start().strip_prefix('=') else {
            continue;
        };
        let source = format!("{}/", src.join(component).display());
        return rest
            .split_whitespace()
            .map(|word| {
                word.replace("$(SOURCE)/", &source)
                    .replace("$(SOURCE)", &source)
            })
            .collect();
    }
    Vec::new()
}

/// The text's lines with backslash continuations joined, the way make reads
/// them.
fn logical_lines(text: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut current = String::new();
    for line in text.lines() {
        match line.strip_suffix('\\') {
            Some(head) => {
                current.push_str(head);
                current.push(' ');
            }
            None => {
                if current.is_empty() {
                    out.push(String::from(line));
                } else {
                    current.push_str(line);
                    out.push(std::mem::take(&mut current));
                }
            }
        }
    }
    if !current.is_empty() {
        out.push(current);
    }
    out
}

/// Apple's corecrypto files, and the `libcc_kext` source that provides the
/// symbols each one gave the kernel.
///
/// The key is the entry `conf/files` names; the value is relative to `Kernel/`.
/// Apple's files carry the Internal Use License Agreement and are never
/// compiled (ADR-12): `sources` drops each of them and the `libcc_kext`
/// component builds the replacement. An empty value records a file whose
/// symbols have no libcc_kext counterpart and no remaining caller:
/// `cc_try_abort.c` serves a corecrypto-only path (`cc_try_abort_if`, which no
/// libcc header declares) and `cc_dit.c` is the deterministic-information table
/// Apple's own ccmode code reads. The arm64 SHA-256 compress routine is also
/// Apple's; `digest/sha2.c` compresses in portable C.
///
/// One file may supply several entries: `misc/cc_misc.c` holds `cc_clear`,
/// `cc_cmp_safe` and `cc_abort`; `digest/ccdigest.c` holds `ccdigest_init`,
/// `ccdigest_update` and `ccdigest_final_64be`; `digest/sha2.c` holds every
/// `ccsha256_*` and `ccsha512_*` symbol.
pub const CORECRYPTO_REPLACEMENTS: &[(&str, &[&str])] = &[
    (
        "osfmk/corecrypto/cc_clear.c",
        &["libcc_kext/src/misc/cc_misc.c"],
    ),
    (
        "osfmk/corecrypto/cc_cmp_safe.c",
        &["libcc_kext/src/misc/cc_misc.c"],
    ),
    (
        "osfmk/corecrypto/cc_abort.c",
        &["libcc_kext/src/misc/cc_misc.c"],
    ),
    ("osfmk/corecrypto/cc_try_abort.c", &[]),
    ("osfmk/corecrypto/cc_dit.c", &[]),
    (
        "osfmk/corecrypto/cccbc.c",
        &["libcc_kext/src/modes/ecb_cbc_ctr.c"],
    ),
    (
        "osfmk/corecrypto/ccdrbg.c",
        &["libcc_kext/src/rand/drbg_hmac.c"],
    ),
    (
        "osfmk/corecrypto/ccdrbg_nisthmac.c",
        &["libcc_kext/src/rand/drbg_hmac.c"],
    ),
    (
        "osfmk/corecrypto/ccdigest_init.c",
        &["libcc_kext/src/digest/ccdigest.c"],
    ),
    (
        "osfmk/corecrypto/ccdigest_update.c",
        &["libcc_kext/src/digest/ccdigest.c"],
    ),
    ("osfmk/corecrypto/ccgcm.c", &["libcc_kext/src/modes/gcm.c"]),
    (
        "osfmk/corecrypto/ccmode_gcm_gf_mult.c",
        &["libcc_kext/src/modes/ghash.c"],
    ),
    (
        "osfmk/corecrypto/ccmode_gcm_mult_h.c",
        &["libcc_kext/src/modes/ghash.c"],
    ),
    ("osfmk/corecrypto/cchkdf.c", &["libcc_kext/src/kdf/hkdf.c"]),
    ("osfmk/corecrypto/cchmac.c", &["libcc_kext/src/mac/hmac.c"]),
    (
        "osfmk/corecrypto/cchmac_init.c",
        &["libcc_kext/src/mac/hmac.c"],
    ),
    (
        "osfmk/corecrypto/cchmac_update.c",
        &["libcc_kext/src/mac/hmac.c"],
    ),
    (
        "osfmk/corecrypto/cchmac_final.c",
        &["libcc_kext/src/mac/hmac.c"],
    ),
    (
        "osfmk/corecrypto/ccdigest_final_64be.c",
        &["libcc_kext/src/digest/ccdigest.c"],
    ),
    (
        "osfmk/corecrypto/ccsha256_di.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha256_initial_state.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha256_K.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha256_ltc_compress.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha256_ltc_di.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha512_di.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha512_initial_state.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha512_K.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha512_ltc_compress.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/corecrypto/ccsha512_ltc_di.c",
        &["libcc_kext/src/digest/sha2.c"],
    ),
    (
        "osfmk/arm64/corecrypto/sha256_compress_arm64.s",
        &["libcc_kext/src/digest/sha2.c"],
    ),
];

/// The replacement list for an Apple corecrypto entry, or `None` when the entry
/// is not one this table records.
fn corecrypto_replacement(entry: &str) -> Option<&'static [&'static str]> {
    CORECRYPTO_REPLACEMENTS
        .iter()
        .find(|(apple, _)| *apple == entry)
        .map(|(_, replacement)| *replacement)
}

/// The first configuration file `doconf` wrote for a component, or `None`
/// before the first generate step. `config.defines` is skipped: it holds the
/// defines for the compile line, not the option table.
fn config_text(out: &Path, component: &str) -> Option<String> {
    let dir = out.join("config").join(component);
    let mut files: Vec<PathBuf> = std::fs::read_dir(&dir)
        .ok()?
        .flatten()
        .map(|entry| entry.path())
        .filter(|path| {
            path.file_name()
                .and_then(|name| name.to_str())
                .is_some_and(|name| name.starts_with("config.") && name != "config.defines")
        })
        .collect();
    files.sort();
    files
        .into_iter()
        .find_map(|path| std::fs::read_to_string(path).ok())
}

/// The config's enabled names, the way `config`'s option table holds them:
/// `options` lines through the evaluator `doconf` already uses, plus the
/// pseudo-devices `conf/files` gates on (`optional ether`, `optional bpfilter`).
fn enabled_options(config: &str) -> BTreeSet<String> {
    let mut names = crate::features::options(config);
    for line in config.lines() {
        let mut words = line.split_whitespace();
        if let Some(keyword) = words.next() {
            if matches!(keyword, "pseudo-device" | "pseudo_device" | "device") {
                if let Some(name) = words.next() {
                    names.insert(name.to_ascii_uppercase());
                }
            }
        }
    }
    names
}

/// What the request names about the config, for the plan-time fallback below.
#[derive(Deserialize)]
struct ConfigRequest {
    target: String,
    config: String,
}

/// The enabled option names for one component. The generated config file is
/// preferred; on a clean output tree it does not exist yet, so the same
/// `doconf` pass the generate edge runs is done here to obtain it. Without an
/// `unifdef` or a readable request the set is empty and only `standard` entries
/// are planned, which is the pre-existing behaviour.
fn component_options(
    src: &Path,
    out: &Path,
    component: &str,
    tools: &BTreeMap<String, PathBuf>,
) -> BTreeSet<String> {
    if let Some(text) = config_text(out, component) {
        return enabled_options(&text);
    }
    let Some(unifdef) = tools.get("unifdef") else {
        return BTreeSet::new();
    };
    let Some(request) = std::fs::read_to_string(out.join("request.json"))
        .ok()
        .and_then(|text| serde_json::from_str::<ConfigRequest>(&text).ok())
    else {
        return BTreeSet::new();
    };
    let dest = out.join("config").join(component);
    let arch = machine(&request.target);
    if crate::features::doconf(src, &dest, component, &request.config, arch, unifdef).is_err() {
        return BTreeSet::new();
    }
    config_text(out, component)
        .map(|text| enabled_options(&text))
        .unwrap_or_default()
}

/// A word after `optional` that sets a flag on the entry rather than naming a
/// config option: `bound-checks` and its variants (`mkmakefile.c:390-430`) and
/// `profiling` (a build mode).
fn option_modifier(word: &str) -> bool {
    word.starts_with("bound-checks") || word == "profiling"
}

/// Whether an `optional` line is selected, the way `mkmakefile.c:431-502`
/// reads it: every name on the line must be enabled (a missing one sends the
/// entry to `invis`). `|` separates alternatives, each an AND-group; `not
/// <name>` inverts one condition (`optional not no_kextd`).
fn optional_selected<'a>(words: impl Iterator<Item = &'a str>, enabled: &BTreeSet<String>) -> bool {
    let mut group_ok = true;
    let mut condition = false;
    let mut negate = false;
    for word in words {
        if word == "|" {
            if group_ok && condition {
                return true;
            }
            group_ok = true;
            condition = false;
            negate = false;
            continue;
        }
        if word == "not" {
            negate = !negate;
            continue;
        }
        if option_modifier(word) {
            continue;
        }
        condition = true;
        let on = enabled.contains(&word.to_ascii_uppercase());
        if on == negate {
            group_ok = false;
        }
        negate = false;
    }
    // A line that names no option is gated on nothing.
    group_ok
}

/// The sources a component's file lists select: every `standard` entry and
/// every `optional` entry whose option the config enables.
///
/// Refused rather than guessed: a keyword that is neither `standard` nor
/// `optional`, and a `standard` entry whose extension has no language id, both
/// stop the plan with the entry named. An entry whose file is not in the tree
/// is skipped: that is a pruned file, and the build is not asked to compile it.
/// Apple's corecrypto files are dropped too, but only when
/// `CORECRYPTO_REPLACEMENTS` names the libcc_kext source that stands in for
/// them (ADR-12); an unrecorded entry is an error, not a silent skip.
fn sources(
    tree: &Path,
    component: &str,
    target: &str,
    enabled: &BTreeSet<String>,
) -> Result<Vec<PathBuf>, String> {
    let conf = tree.join(component).join("conf");
    let mut lists = vec![conf.join("files")];
    let arch = conf.join(format!("files.{}", machine(target)));
    if arch.is_file() {
        lists.push(arch);
    }
    let mut out = Vec::new();
    // `mkmakefile.c:343` marks a repeated path invisible; `bsd/conf/files`
    // names `bsd/kern/kern_core.c` under both coredump options, so plan it once.
    let mut seen = BTreeSet::new();
    for list in lists {
        let text = std::fs::read_to_string(&list)
            .map_err(|e| format!("E-HOOK-COMPILE: cannot read {}: {e}", list.display()))?;
        for line in text.lines() {
            let line = line.trim_end();
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let mut words = line.split_whitespace();
            let (Some(entry), Some(kind)) = (words.next(), words.next()) else {
                continue;
            };
            if entry.starts_with("OPTIONS/") {
                continue;
            }
            match kind {
                "optional" => {
                    if !optional_selected(words, enabled) {
                        continue;
                    }
                }
                "standard" => {}
                other => {
                    return Err(format!(
                        "E-HOOK-COMPILE: {} says {other}, not standard or optional",
                        line
                    ))
                }
            }
            // Apple's corecrypto is not open source — its files carry the
            // Internal Use License Agreement — and ADR-12 replaces it with
            // BoringSSL's `libcc_kext` (`Docs/design/DECISIONS.md:115`), so
            // the file is dropped in favour of the libcc_kext source(s)
            // `CORECRYPTO_REPLACEMENTS` records for it. An entry the table
            // does not name is refused rather than skipped: a new Apple
            // crypto file must come with a decision about its replacement.
            if entry.contains("/corecrypto/") {
                if corecrypto_replacement(entry).is_none() {
                    return Err(format!(
                        "E-HOOK-COMPILE: {entry} has no libcc_kext replacement in \
                         CORECRYPTO_REPLACEMENTS"
                    ));
                }
                continue;
            }
            // File lists name paths from the source root, not from the
            // component: `libkern/conf/files` says `libkern/mkext.c`.
            let source = tree.join(entry);
            if !source.is_file() {
                continue;
            }
            if language(&source).is_none() {
                return Err(format!(
                    "E-HOOK-COMPILE: {} has no language id in rv's table",
                    source.display()
                ));
            }
            if !seen.insert(source.clone()) {
                continue;
            }
            out.push(source);
        }
    }
    Ok(out)
}

/// The flags every source of `component` compiles with, in `MakeInc.def`'s
/// order, then the two measured roots, then the defines and the template line.
/// The `EXPORT_HDRS` roots the plan actually lays headers under: the first
/// segment of every directory the export step walks (`exporthdrs::DIRS`), and
/// `libkern`, where `version.rs` writes `EXPORT_HDRS/libkern/libkern/version.h`
/// from the source template. A component outside this set (`iokit`,
/// `pexpert`, `libsa`) has no exported header to find, so its export root is
/// not a flag; its source root in `IMPORTED` still answers `<pexpert/...>`.
fn exported_roots(src: &Path) -> BTreeSet<String> {
    let mut roots: BTreeSet<String> = crate::exporthdrs::DIRS
        .iter()
        .filter_map(|dir| dir.split('/').next())
        .map(String::from)
        .collect();
    if src.join("libkern/libkern/version.h.template").is_file() {
        roots.insert(String::from("libkern"));
    }
    roots
}

/// `<corecrypto/ccsha.h>`'s root. `src` is `Kernel/xnu` when the hook runs
/// against the tree, which puts `libcc_kext` beside it, but a staged build
/// hands the hook `<out>/xnu/src`; there the assembly root is the repository's
/// `Kernel/libcc_kext`, so both layouts are tried from each ancestor.
fn libcc_include(src: &Path) -> Option<PathBuf> {
    for root in src.ancestors() {
        for candidate in [
            root.join("libcc_kext").join("include"),
            root.join("Kernel").join("libcc_kext").join("include"),
        ] {
            if candidate.is_dir() {
                return Some(candidate);
            }
        }
    }
    None
}

/// Refuse a `-I` that can never resolve: neither a directory in the source
/// tree, nor one a generate edge writes before this compile (`<out>` for mig,
/// `<out>/config/<component>` for doconf), nor one an export edge fills.
fn check_include_roots(
    out: &Path,
    component: &str,
    flags: &[String],
    exported: &BTreeSet<String>,
) -> Result<(), String> {
    let mut planned = vec![out.to_path_buf(), out.join("config").join(component)];
    planned.extend(
        exported
            .iter()
            .map(|root| out.join("EXPORT_HDRS").join(root)),
    );
    let mut previous = "";
    for word in flags {
        let path = match word.strip_prefix("-I") {
            Some(rest) if !rest.is_empty() => Some(Path::new(rest)),
            Some(_) => None,
            None if previous == "-I" => Some(Path::new(word)),
            None => None,
        };
        previous = word;
        let Some(path) = path else {
            continue;
        };
        if path.is_dir() || planned.iter().any(|dir| dir == path) {
            continue;
        }
        return Err(format!(
            "E-HOOK-COMPILE: {component} includes {}, which is neither in the source tree nor produced by its generate or export edges",
            path.display()
        ));
    }
    Ok(())
}

pub(crate) fn flags(
    src: &Path,
    out: &Path,
    component: &str,
    target: &str,
    board: &str,
) -> Result<Vec<String>, String> {
    let mut flags: Vec<String> = Vec::new();
    let include = |path: PathBuf, flags: &mut Vec<String>| {
        flags.push(String::from("-I"));
        flags.push(path.display().to_string());
    };
    include(out.join("config").join(component), &mut flags);
    let glue = out.join("config").join("machine");
    if glue.is_dir() {
        include(glue, &mut flags);
    }
    // mig writes `<out>/mach/task.h`, so `<out>` is the root that answers
    // `<mach/task.h>`.
    include(out.to_path_buf(), &mut flags);
    include(src.join(component), &mut flags);
    // `<machine/types.h>`: `bsd/machine/types.h` is the kernel's copy, and it
    // has to be found before `osfmk/libsa/machine`'s boot copy.
    include(src.join("bsd"), &mut flags);
    let exported = exported_roots(src);
    for imported in IMPORTED {
        if exported.contains(*imported) {
            include(out.join("EXPORT_HDRS").join(imported), &mut flags);
        }
    }
    // `EXTERNAL_HEADERS` keeps its `INCFLAGS_EXTERN` place for the headers that
    // are still there (`stdint.h`, `machine/...`); corecrypto is not one of
    // them: Apple's files are pruned, so falling through to libcc_kext is what
    // answers `<corecrypto/...>` and there is nothing left to shadow.
    include(src.join("EXTERNAL_HEADERS"), &mut flags);
    if let Some(include_root) = libcc_include(src) {
        include(include_root, &mut flags);
    }
    // `INCFLAGS_MAKEFILE` follows `INCFLAGS_EXTERN` (`MakeInc.def:1225`), not
    // the component's own root: `osfmk`'s `-I$(SOURCE)libsa`
    // (`osfmk/conf/Makefile.template:33`) answers `<machine/types.h>` with
    // `osfmk/libsa/machine/types.h`, the 32-bit boot copy, if it is searched
    // before `bsd/machine/types.h`. Its words already carry their `-I`.
    flags.extend(template_includes(src, component));
    // The machine glue is written as thin headers that include their
    // arch-local sibling (`osfmk/machine/trap.h` includes `arm/trap.h`), so
    // the osfmk source root is on every compile's path, not only osfmk's.
    include(src.join("osfmk"), &mut flags);
    // `<pexpert/arm64/board_config.h>` and its neighbours are in the source
    // tree but not exported yet, so each component's source root follows its
    // export directory: a header the export step does not carry is still found
    // where XNU keeps it, and an exported one still wins.
    for imported in IMPORTED {
        if *imported != component {
            include(src.join(imported), &mut flags);
        }
    }
    if component == "osfmk" {
        include(src.join("osfmk").join("libsa"), &mut flags);
    }
    for define in DEFINES {
        flags.push(String::from(*define));
    }
    match machine(target) {
        "arm64" => flags.extend(ARM64_DEFINES.iter().map(|d| String::from(*d))),
        "x86_64" => flags.extend(X86_64_DEFINES.iter().map(|d| String::from(*d))),
        other => {
            return Err(format!(
                "E-HOOK-COMPILE: no define list for {other}; MakeInc.def names arm64 and x86_64"
            ))
        }
    }
    flags.extend(crate::boards::defines(target, board)?);
    flags.extend(template_flags(&src.join(component).join("conf"))?);
    // `CONFIG_DEFINES` (`mkmakefile.c:196-206`), which doconf writes beside the
    // option headers: without it no `CONFIG_SCHED_*` reaches a source and
    // `osfmk/kern/sched_prim.h:869` refuses every osfmk compile.
    let config_defines = out.join("config").join(component).join("config.defines");
    if let Ok(text) = std::fs::read_to_string(&config_defines) {
        // One definition per line: a value may hold spaces
        // (`CONFIG_NMBCLUSTERS`), so the file cannot be split on whitespace.
        flags.extend(
            text.lines()
                .map(str::trim)
                .filter(|line| !line.is_empty())
                .map(String::from),
        );
    }
    check_include_roots(out, component, &flags, &exported)?;
    Ok(flags)
}

/// The compile edges for `COMPONENTS`, or none when the request names no `cc`
/// (the plan stays readable without a compiler).
pub fn plan(
    src: &Path,
    out: &Path,
    target: &str,
    board: &str,
    tools: &BTreeMap<String, PathBuf>,
) -> Result<Vec<Compile>, String> {
    if !tools.contains_key("cc") {
        return Ok(Vec::new());
    }
    let mut edges = Vec::new();
    for component in COMPONENTS {
        let enabled = component_options(src, out, component, tools);
        let list = sources(src, component, target, &enabled)?;
        // `san/conf/files` names only `optional` entries, so a component with
        // no `standard` source plans no edge rather than failing: the build is
        // not asked for something the file lists do not ask to compile.
        if list.is_empty() {
            continue;
        }
        let flags = flags(src, out, component, target, board)?;
        for source in list {
            let lang = language(&source)
                .ok_or_else(|| format!("E-HOOK-COMPILE: {} has no language", source.display()))?;
            edges.push(Compile {
                source,
                lang: String::from(lang),
                flags: flags.clone(),
                emit: None,
            });
        }
    }
    Ok(edges)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tree() -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .join("Kernel")
            .join("xnu")
    }

    /// `COMPONENTS` is a hand-written list with a documented claim — "every
    /// component the tree carries a `conf/files` for". A ninth `conf/files`
    /// would otherwise be planned by nobody, and a dropped name would leave
    /// its component silently unbuilt. Both directions, from the tree.
    #[test]
    fn components_is_exactly_the_set_of_components_with_conf_files() {
        let dir = tree();
        let mut in_tree: Vec<String> = std::fs::read_dir(&dir)
            .unwrap()
            .flatten()
            .filter(|e| e.path().join("conf/files").is_file())
            .map(|e| e.file_name().to_string_lossy().into_owned())
            .collect();
        in_tree.sort();
        let mut listed: Vec<String> = COMPONENTS.iter().map(|c| c.to_string()).collect();
        listed.sort();
        assert_eq!(
            listed, in_tree,
            "COMPONENTS and Kernel/xnu/*/conf/files disagree"
        );
    }

    #[test]
    fn libkern_selects_every_standard_entry_that_is_in_the_tree() {
        let tree = tree();
        let got = sources(&tree, "libkern", "arm64-ravynos", &BTreeSet::new()).expect("sources");
        let text = std::fs::read_to_string(tree.join("libkern/conf/files")).unwrap();
        let mut wanted = 0;
        for line in text.lines() {
            let mut words = line.split_whitespace();
            let (Some(entry), Some(kind)) = (words.next(), words.next()) else {
                continue;
            };
            if kind == "standard" && tree.join(entry).is_file() {
                wanted += 1;
            }
        }
        assert!(wanted > 0, "the list names standard sources");
        assert_eq!(got.len(), wanted, "n standard entries in the tree");
        assert!(got.iter().all(|s| s.is_file()));
    }

    /// A throwaway tree with one component, `fake`, whose `conf/files` is
    /// `lines`; each path in `files` is created so it survives the is_file test.
    fn fake_tree(test: &str, lines: &str, files: &[&str]) -> PathBuf {
        let root = crate::test_dir(test);
        std::fs::create_dir_all(root.join("fake/conf")).unwrap();
        std::fs::write(root.join("fake/conf/files"), lines).unwrap();
        for file in files {
            let path = root.join(file);
            std::fs::create_dir_all(path.parent().unwrap()).unwrap();
            std::fs::write(path, "").unwrap();
        }
        root
    }

    #[test]
    fn a_standard_source_is_always_selected() {
        let root = fake_tree("compile-standard", "fake/a.c standard\n", &["fake/a.c"]);
        let got = sources(&root, "fake", "x86_64-ravynos", &BTreeSet::new()).expect("sources");
        assert_eq!(got, vec![root.join("fake/a.c")]);
    }

    #[test]
    fn a_repeated_entry_is_planned_once() {
        let root = fake_tree(
            "compile-duplicate",
            "fake/a.c standard\nfake/a.c standard\n",
            &["fake/a.c"],
        );
        let got = sources(&root, "fake", "x86_64-ravynos", &BTreeSet::new()).expect("sources");
        assert_eq!(got, vec![root.join("fake/a.c")]);
    }

    #[test]
    fn an_optional_source_is_selected_when_its_option_is_on() {
        let root = fake_tree(
            "compile-optional-on",
            "fake/a.c optional foo\n",
            &["fake/a.c"],
        );
        let enabled = BTreeSet::from([String::from("FOO")]);
        let got = sources(&root, "fake", "x86_64-ravynos", &enabled).expect("sources");
        assert_eq!(got, vec![root.join("fake/a.c")]);
    }

    #[test]
    fn an_optional_source_is_skipped_when_its_option_is_off() {
        let root = fake_tree(
            "compile-optional-off",
            "fake/a.c optional foo\n",
            &["fake/a.c"],
        );
        let got = sources(&root, "fake", "x86_64-ravynos", &BTreeSet::new()).expect("sources");
        assert!(got.is_empty(), "foo is off: {:?}", got);
    }

    #[test]
    fn a_multi_option_line_needs_every_name_it_lists() {
        let root = fake_tree(
            "compile-multi",
            "fake/a.c optional foo bar\n",
            &["fake/a.c"],
        );
        let partial = BTreeSet::from([String::from("BAR")]);
        let got = sources(&root, "fake", "x86_64-ravynos", &partial).expect("sources");
        assert!(got.is_empty(), "bar alone is not enough: {:?}", got);

        let both = BTreeSet::from([String::from("FOO"), String::from("BAR")]);
        let got = sources(&root, "fake", "x86_64-ravynos", &both).expect("sources");
        assert_eq!(got, vec![root.join("fake/a.c")]);
    }

    #[test]
    fn an_alternative_group_is_an_or() {
        let root = fake_tree(
            "compile-alternative",
            "fake/a.c optional foo | bar\n",
            &["fake/a.c"],
        );
        let enabled = BTreeSet::from([String::from("BAR")]);
        let got = sources(&root, "fake", "x86_64-ravynos", &enabled).expect("sources");
        assert_eq!(got, vec![root.join("fake/a.c")]);
    }

    #[test]
    fn a_not_option_line_is_selected_when_the_option_is_off() {
        let root = fake_tree("compile-not", "fake/a.c optional not foo\n", &["fake/a.c"]);
        let got = sources(&root, "fake", "x86_64-ravynos", &BTreeSet::new()).expect("sources");
        assert_eq!(got, vec![root.join("fake/a.c")]);
    }

    #[test]
    fn the_flags_follow_makeincs_order_and_carry_the_template_line() {
        let src = tree();
        let out = PathBuf::from("/obj");
        let flags = flags(&src, &out, "libkern", "arm64-ravynos", "RVVIRT").expect("flags");
        let text = flags.join(" ");
        let config = flags
            .iter()
            .position(|f| f == "/obj/config/libkern")
            .unwrap();
        let export = flags
            .iter()
            .position(|f| f == "/obj/EXPORT_HDRS/osfmk")
            .unwrap();
        assert!(config < export, "the component's config root comes first");
        assert!(text.contains("-include meta_features.h"));
        assert!(text.contains("-DLIBKERN_KERNEL_PRIVATE"));
        assert!(text.contains("-D__ARM64__"));
        assert!(text.contains(&format!("-I {}", src.join("bsd").display())));
    }

    /// `INCFLAGS_MAKEFILE` is searched after `INCFLAGS_EXTERN`
    /// (`MakeInc.def:1225`), and `osfmk`'s entry is `-I$(SOURCE)libsa`
    /// (`osfmk/conf/Makefile.template:33`). Searched earlier, it answered
    /// `<machine/types.h>` with `osfmk/libsa/machine/types.h` — the 32-bit boot
    /// copy, whose `bit64_t` is a pair of `int` — instead of the kernel's
    /// `bsd/machine/types.h`, and every osfmk compile failed in
    /// `EXTERNAL_HEADERS/stdint.h` on `u_int8_t`.
    #[test]
    fn the_template_include_root_is_searched_after_the_exported_headers() {
        let src = tree();
        let out = PathBuf::from("/obj");
        let flags = flags(&src, &out, "osfmk", "arm64-ravynos", "RVVIRT").expect("flags");
        // Both forms are emitted: `INCFLAGS_MAKEFILE` carries `-I` on the word.
        let dirs: Vec<String> = flags
            .iter()
            .enumerate()
            .filter_map(|(i, flag)| {
                if flag == "-I" {
                    flags.get(i + 1).cloned()
                } else {
                    flag.strip_prefix("-I").map(String::from)
                }
            })
            .filter(|dir| !dir.is_empty())
            .collect();
        let position = |want: &Path| {
            let want = want.display().to_string();
            dirs.iter()
                .position(|dir| *dir == want)
                .unwrap_or_else(|| panic!("no -I {want} in {dirs:?}"))
        };
        let libsa = position(&src.join("osfmk").join("libsa"));
        let bsd = position(&src.join("bsd"));
        let extern_headers = position(&src.join("EXTERNAL_HEADERS"));
        assert!(
            bsd < libsa,
            "the kernel's bsd root is searched first: {dirs:?}"
        );
        assert!(
            extern_headers < libsa,
            "INCFLAGS_MAKEFILE follows INCFLAGS_EXTERN: {dirs:?}"
        );
    }

    #[test]
    fn no_cc_means_no_compile_edge() {
        let src = tree();
        let out = PathBuf::from("/obj");
        let edges = plan(&src, &out, "arm64-ravynos", "RVVIRT", &BTreeMap::new()).expect("plan");
        assert!(edges.is_empty());
    }

    /// `bsd` and `iokit` write `CFLAGS+=` across backslash continuations
    /// (`bsd/conf/Makefile.template`), and the force-include sits on the
    /// second physical line: the reader joins them before splitting.
    #[test]
    fn a_continued_cflags_line_is_read_as_one() {
        let conf = crate::test_dir("compile-continued-cflags");
        std::fs::create_dir_all(&conf).unwrap();
        std::fs::write(
            conf.join("Makefile.template"),
            "CFLAGS+= -DBSD_BUILD -DKERNEL_PRIVATE \\\n\t-include meta_features.h \\\n\t-DMACH_KERNEL_PRIVATE\n",
        )
        .unwrap();
        let flags = template_flags(&conf).expect("flags");
        assert!(flags.contains(&String::from("-include")), "{flags:?}");
        assert!(
            flags.contains(&String::from("meta_features.h")),
            "{flags:?}"
        );
        assert!(flags.contains(&String::from("-DBSD_BUILD")), "{flags:?}");
        assert!(
            flags.contains(&String::from("-DMACH_KERNEL_PRIVATE")),
            "{flags:?}"
        );
    }

    /// `bsd`'s and `iokit`'s templates wrote the force-include in a form the
    /// reader did not accept, and the plan refused them outright; both now
    /// plan their `standard` sources.
    #[test]
    fn every_component_that_names_a_standard_source_plans_one() {
        let src = tree();
        for component in IMPORTED {
            let listed =
                sources(&src, component, "arm64-ravynos", &BTreeSet::new()).expect(component);
            if component == &"san" {
                assert!(listed.is_empty(), "san names only optional entries");
                continue;
            }
            assert!(!listed.is_empty(), "{component} names no source");
            let flags = flags(
                &src,
                Path::new("/obj"),
                component,
                "arm64-ravynos",
                "RVVIRT",
            )
            .unwrap_or_else(|e| panic!("{component}: {e}"));
            assert!(
                flags.iter().any(|f| f == "meta_features.h"),
                "{component}: {:?}",
                flags
            );
        }
    }

    /// Apple's corecrypto is not open source, so no Apple corecrypto source
    /// reaches the kernel: ADR-12 replaces it with BoringSSL's `libcc_kext`,
    /// whose component builds the replacement instead.
    #[test]
    fn no_corecrypto_source_is_planned() {
        let src = tree();
        let listed = sources(&src, "osfmk", "arm64-ravynos", &BTreeSet::new()).expect("osfmk");
        assert!(!listed.is_empty(), "osfmk names sources");
        for source in &listed {
            assert!(
                !source.to_string_lossy().contains("/corecrypto/"),
                "{} is Apple's corecrypto",
                source.display()
            );
        }
    }

    /// Every Apple corecrypto entry the osfmk file lists name must have a
    /// recorded libcc_kext replacement, and that source must exist: a new
    /// Apple crypto file cannot be dropped without saying who replaces it.
    #[test]
    fn every_corecrypto_entry_names_its_libcc_kext_replacement() {
        let src = tree();
        let kernel = src.parent().unwrap();
        let mut apple: Vec<String> = Vec::new();
        for list in ["osfmk/conf/files", "osfmk/conf/files.arm64"] {
            let text = std::fs::read_to_string(src.join(list)).unwrap();
            for line in text.lines() {
                let mut words = line.split_whitespace();
                let (Some(entry), Some("standard")) = (words.next(), words.next()) else {
                    continue;
                };
                if entry.contains("/corecrypto/") {
                    apple.push(String::from(entry));
                }
            }
        }
        assert_eq!(apple.len(), 30, "the osfmk file lists name 30 crypto files");
        for entry in &apple {
            let replacement = corecrypto_replacement(entry)
                .unwrap_or_else(|| panic!("{entry} has no libcc_kext replacement"));
            for file in replacement {
                assert!(
                    kernel.join(file).is_file(),
                    "{file} (for {entry}) is not in the tree"
                );
            }
        }
        for (entry, _) in CORECRYPTO_REPLACEMENTS {
            assert!(
                apple.iter().any(|known| known == entry),
                "{entry} is recorded but the file lists do not name it"
            );
        }
        assert_eq!(
            corecrypto_replacement("osfmk/corecrypto/cc_clear.c"),
            Some(&["libcc_kext/src/misc/cc_misc.c"][..]),
            "cc_clear, cc_cmp_safe and cc_abort live in cc_misc.c"
        );
        assert_eq!(
            corecrypto_replacement("osfmk/corecrypto/ccsha256_di.c"),
            Some(&["libcc_kext/src/digest/sha2.c"][..]),
            "ccsha256_di is libcc_kext's SHA-256 descriptor"
        );
    }

    /// ADR-12's replacement is the only corecrypto in the vendored tree: Apple's
    /// 44 sources and 42 headers are pruned (`VENDORS`), so libcc_kext's root is
    /// what answers `<corecrypto/...>` and no copy of ours is shadowed.
    #[test]
    fn the_libcc_kext_root_is_the_corecrypto_interface() {
        let src = tree();
        let flags = flags(
            &src,
            Path::new("/obj"),
            "libkern",
            "arm64-ravynos",
            "RVVIRT",
        )
        .expect("flags");
        let libcc = flags
            .iter()
            .position(|f| {
                f == &src
                    .parent()
                    .unwrap()
                    .join("libcc_kext/include")
                    .display()
                    .to_string()
            })
            .expect("the libcc_kext include root is on the path");
        let external = flags
            .iter()
            .position(|f| f == &src.join("EXTERNAL_HEADERS").display().to_string())
            .expect("EXTERNAL_HEADERS is on the path");
        assert!(
            external < libcc,
            "EXTERNAL_HEADERS at {external} precedes libcc_kext/include at {libcc}"
        );
        assert!(
            !src.join("EXTERNAL_HEADERS/corecrypto").exists(),
            "Apple's corecrypto headers must be pruned (VENDORS); a reappearing file \
             would shadow libcc_kext's declaration of the same name"
        );
        assert!(
            !src.join("osfmk/corecrypto").exists(),
            "Apple's corecrypto sources must be pruned (VENDORS); they are \
             Internal Use License Agreement files and are in no build edge"
        );
    }

    /// The names the kernel includes that only libcc_kext answers, i.e. the
    /// whole corecrypto interface Apple's pruned tree no longer carries. Kept as
    /// an explicit list so the set is a written claim: a header appearing or
    /// vanishing without this list changing fails the test below.
    const OURS_ALONE_HEADERS: &[&str] = &[
        "cc.h",
        "ccaes.h",
        "ccchacha20poly1305.h",
        "ccdes.h",
        "ccdigest.h",
        "ccdigest_priv.h",
        "ccdrbg.h",
        "cchmac.h",
        "cckprng.h",
        "ccmode.h",
        "ccn.h",
        "ccpad.h",
        "ccrng.h",
        "ccrsa.h",
        "ccsha1.h",
        "ccsha2.h",
    ];

    /// Every `<corecrypto/NAME>` the kernel's own sources include is answered by
    /// exactly one of the two roots, in the order the flags put them on the path.
    #[test]
    fn the_kernel_corecrypto_header_names_all_resolve() {
        let src = tree();
        let kernel = src.parent().unwrap();
        let apple = src.join("EXTERNAL_HEADERS/corecrypto");
        let ours = kernel.join("libcc_kext/include/corecrypto");

        let mut included: BTreeSet<String> = BTreeSet::new();
        fn scan(dir: &Path, out: &mut BTreeSet<String>) {
            let Ok(entries) = std::fs::read_dir(dir) else {
                return;
            };
            for entry in entries.flatten() {
                let path = entry.path();
                if path.is_dir() {
                    scan(&path, out);
                    continue;
                }
                let Ok(text) = std::fs::read_to_string(&path) else {
                    continue;
                };
                for line in text.lines() {
                    let Some(rest) = line.trim_start().strip_prefix("#include <corecrypto/") else {
                        continue;
                    };
                    let Some(name) = rest.strip_suffix('>') else {
                        continue;
                    };
                    out.insert(String::from(name));
                }
            }
        }
        for dir in ["osfmk", "bsd", "libkern"] {
            scan(&src.join(dir), &mut included);
        }

        let mut ours_alone: Vec<&str> = Vec::new();
        for name in &included {
            assert!(
                ours.join(name).is_file(),
                "<corecrypto/{name}> is included by the kernel and libcc_kext does not \
                 carry it; Apple's headers are pruned (VENDORS)"
            );
            if !apple.join(name).exists() {
                ours_alone.push(name);
            }
        }
        ours_alone.sort_unstable();
        let mut expected = OURS_ALONE_HEADERS.to_vec();
        expected.sort_unstable();
        assert_eq!(
            ours_alone, expected,
            "the corecrypto names the kernel includes changed; update \
             OURS_ALONE_HEADERS and say which header moved"
        );

        // libcc_kext's own sources resolve against the same root.
        let mut needed: BTreeSet<String> = BTreeSet::new();
        scan(&kernel.join("libcc_kext/src"), &mut needed);
        for name in &needed {
            assert!(
                ours.join(name).is_file(),
                "libcc_kext's own sources include <corecrypto/{name}>, which it does \
                 not carry"
            );
        }
    }

    /// `security` reaches `<bsd/bsm/audit.h>` through its own
    /// `INCFLAGS_MAKEFILE` line, expanded from `$(SOURCE)`. The flag is
    /// `security/..` — the source root — with one separator, not `security//..`.
    #[test]
    fn the_security_template_include_is_expanded() {
        let src = tree();
        let flags = flags(
            &src,
            Path::new("/obj"),
            "security",
            "arm64-ravynos",
            "RVVIRT",
        )
        .expect("security flags");
        let root = src.join("security").join("..");
        let expected = format!("-I{}", root.display());
        let flag = flags
            .iter()
            .find(|f| *f == &expected)
            .unwrap_or_else(|| panic!("{expected} is missing from {flags:?}"));
        assert!(!flags.iter().any(|f| f.contains("$(SOURCE)")), "{flags:?}");
        let expanded = Path::new(flag.trim_start_matches("-I"));
        assert_eq!(
            std::fs::canonicalize(expanded).unwrap(),
            std::fs::canonicalize(&src).unwrap(),
            "security/.. is the xnu source root"
        );
    }

    /// `osfmk`'s template writes `-I$(SOURCE)libsa`, and `$(SOURCE)` ends in a
    /// separator the way `MakeInc.dir:51` sets it: the flag names the
    /// `osfmk/libsa` directory, not `osfmklibsa`.
    #[test]
    fn the_osfmk_template_include_resolves_libsa() {
        let src = tree();
        let flags = flags(&src, Path::new("/obj"), "osfmk", "arm64-ravynos", "RVVIRT")
            .expect("osfmk flags");
        let libsa = src.join("osfmk").join("libsa");
        let expected = format!("-I{}", libsa.display());
        assert!(flags.iter().any(|f| f == &expected), "{flags:?}");
        assert!(libsa.is_dir(), "{} is a directory", libsa.display());
        assert!(!flags.iter().any(|f| f.contains("osfmklibsa")), "{flags:?}");
    }

    /// Only an export root the export step fills is a flag. `iokit`,
    /// `pexpert` and `libsa` export no header the plan lays, so their
    /// `EXPORT_HDRS` directories would never exist; their source roots in
    /// `IMPORTED` still answer `<pexpert/pexpert.h>`.
    #[test]
    fn the_flags_name_only_export_roots_the_export_step_lays() {
        let src = tree();
        let flags = flags(
            &src,
            Path::new("/obj"),
            "libkern",
            "arm64-ravynos",
            "RVVIRT",
        )
        .expect("flags");
        assert!(
            flags.iter().any(|f| f == "/obj/EXPORT_HDRS/osfmk"),
            "{flags:?}"
        );
        for dead in ["iokit", "pexpert", "libsa"] {
            let root = format!("/obj/EXPORT_HDRS/{dead}");
            assert!(!flags.iter().any(|f| f == &root), "{root}: {flags:?}");
        }
    }

    /// Every `-I` on a real compile edge either names a directory the source
    /// tree has or one a generate/export edge writes.
    #[test]
    fn the_real_plan_names_no_dead_include_root() {
        let src = tree();
        let flags = flags(&src, Path::new("/obj"), "osfmk", "arm64-ravynos", "RVVIRT")
            .expect("osfmk flags");
        let mut previous = "";
        for word in &flags {
            let path = match word.strip_prefix("-I") {
                Some(rest) if !rest.is_empty() => Some(Path::new(rest)),
                Some(_) => None,
                None if previous == "-I" => Some(Path::new(word)),
                None => None,
            };
            previous = word;
            let Some(path) = path else {
                continue;
            };
            if path.starts_with("/obj") {
                continue;
            }
            assert!(path.is_dir(), "dead include root {}", path.display());
        }
        assert!(!flags.iter().any(|f| f.contains("osfmklibsa")), "{flags:?}");
    }

    /// A template that names a path no directory and no edge provides is a
    /// plan error naming the component and the path, not a clang flag that
    /// cannot resolve.
    #[test]
    fn a_template_include_with_no_directory_is_refused() {
        let root = crate::test_dir("compile-dead-include");
        std::fs::create_dir_all(root.join("fake")).unwrap();
        std::fs::write(root.join("fake/x.c"), "").unwrap();
        std::fs::create_dir_all(root.join("EXTERNAL_HEADERS")).unwrap();
        std::fs::create_dir_all(root.join("osfmk/libsa")).unwrap();
        for component in COMPONENTS {
            let conf = root.join(component).join("conf");
            std::fs::create_dir_all(&conf).unwrap();
            std::fs::write(conf.join("files"), "fake/x.c standard\n").unwrap();
            let mut template =
                String::from("CFLAGS+= -include $(OBJDIR)/config/$(COMPONENT)/meta_features.h\n");
            if *component == "osfmk" {
                template.push_str("INCFLAGS_MAKEFILE= -I$(SOURCE)missing\n");
            }
            std::fs::write(conf.join("Makefile.template"), template).unwrap();
        }
        let tools = BTreeMap::from([("cc".to_string(), PathBuf::from("/usr/bin/cc"))]);
        let err = plan(&root, Path::new("/obj"), "x86_64-ravynos", "none", &tools)
            .expect_err("a dead include root is refused");
        assert!(err.contains("E-HOOK-COMPILE"), "{err}");
        assert!(err.contains("osfmk"), "{err}");
        assert!(err.contains("missing"), "{err}");
    }
}
