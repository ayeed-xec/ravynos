<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# xnuhook

The build hook of the `xnu` component (SYSTEM-DESIGN.md S05). It follows the
S01 hook contract, version 1: `xnuhook --request <request.json>` writes
`<out>/plan.json` and runs nothing itself. `rv build xnu -t <target>` builds
it for `host`, runs it twice on `build/<target>/xnu/request.json`, builds the
plan's edges with ninja and exits 3 with `E-NOT-BUILT S05`, because the plan
links no kernel.

State: incomplete. The plan holds its generate steps today:

- **Parsers (ADR-17).** `libkern/c++/OSUnserialize.y` and
  `libkern/c++/OSUnserializeXML.y` are regenerated as their header comments
  say under "to build" (`OSUnserialize.y:41-43`, `OSUnserializeXML.y:38-40`).
  byacc runs with the symbol prefix the comment names (`-p OSUnserialize`,
  `-p OSUnserializeXML`) and writes `<out>/parsers/<name>.tab.c`. Then
  `xnuhook --post`, an edge of the same plan, writes the grammar's first 50
  lines (its licence header) followed by the parser with the comment's `sed`
  substitution: `stdio.h` becomes `stddef.h` in `OSUnserialize.cpp`, and
  `#include <stdio.h>` is dropped from the XML parser. Each result lies under
  `<out>/parsers/` at the path upstream ships it at:
  `libkern/c++/OSUnserialize.cpp` and
  `libkern/libkern/c++/OSUnserializeXMLSharedImplementation.h`.
  `OSUnserializeXML.cpp` includes the latter as
  `<libkern/c++/OSUnserializeXMLSharedImplementation.h>`, which XNU finds
  through `-I$(SRCROOT)/libkern` (`INCFLAGS_GEN`, `MakeInc.def:1228`); the
  W1 compile adds `-I<out>/parsers/libkern` beside it. That is the S05
  destination `libkern/libkern/c++/`; it is a search path, not a file the
  plan's `install` (sysroot-relative, S01) copies anywhere.

- **Exported headers (`EXPORT_HDRS`).** `makedefs/MakeInc.rule` copies every
  header a directory lists in `EXPORT_MI_LIST` from `<source>/<name>` to
  `<out>/EXPORT_HDRS/<component>/<EXPORT_MI_DIR>/<name>`, and the compile's
  include path is `-I<out>/EXPORT_HDRS/<component>`. The plan reads each
  directory it lays out — `osfmk/libsa`, `bsd/sys` and `security` — and emits
  one `xnuhook --export <header> <EXPORT_HDRS path>` edge per header. The first
  answers `<string.h>` with `osfmk/libsa/string.h`, the wrapper
  `libkern/mkext.c` stops at; the second answers the `<sys/cdefs.h>` that
  wrapper includes; the third answers `<security/mac.h>`, which osfmk's
  `kern/` sources include, from `security/Makefile`'s
  `EXPORT_MI_DIR = security` and its seven `PRIVATE_KERNELFILES`. `cargo test`
  proves the first two and the third with `clang -H`: `<string.h>`,
  `<sys/cdefs.h>` and `<security/mac.h>` resolve to the exported files with the
  layout on the path, and each is `file not found` without its directory.

  The evaluator models the subset XNU writes export lists in: `=`, `:=`,
  `?=` and `+=`, `export`, continuations, comments,
  `ifeq`/`ifneq`/`ifdef`/`ifndef`/`else`/`endif`, and the functions `sort`,
  `strip`, `filter`, `filter-out`, `patsubst`, `empty` and `wildcard`. It skips the four
  `makedefs/MakeInc.*` includes and seeds the values a macOS-family build
  fixes (`PLATFORM=MacOSX`, the embedded and simulator platform lists) plus
  the target's `CURRENT_ARCH_CONFIG` (`arm64-ravynos` is `ARM64`). It also
  skips a rule and its recipe: `bsd/sys` carries `$(OBJROOT)/cscope.genhdrs:`
  and the rules that build its generated headers, and a recipe runs in the
  shell, so it sets no make variable and cannot change an export list. A tab
  line with no rule above it, a function it does not model, and a header the
  directory does not hold are still refused with `E-HOOK-EXPORT` rather than
  planned, so a layout is never guessed. `EXPORT_MI_GEN_LIST` names
  headers no file in the tree holds (`sys/syscall.h`, `sysproto.h`); they are
  kept out of the copy edges and returned by `generated_exports`, because the
  generator that writes them owns them. The rest of `EXPINC_SUBDIRS` joins
  `exporthdrs::DIRS` as the conditionals its Makefiles carry are modelled;
  `osfmk/kern` is the latest, and `patsubst` is why it can be —
  `EXPORT_MI_LIST` words its tightbeam entries as `$(patsubst %.tbmodule,…)`
  over a `$(TIGHTBEAM_MODULES)` the kernel's context leaves empty. It plans
  110 edges, `<kern/priority_queue.h>` among them.

- **Doconf and the option headers.** `SETUP/config/doconf` builds a component's
  `config.<SYS>_<CPU>` from `config/MASTER` and `config/MASTER.<cpu>.<platform>`
  (here `MASTER.arm64.MacOSX`), and `SETUP/config/mkheaders.c` then writes one
  header per `OPTIONS/<name> optional <name>` entry in the component's
  `conf/files` and `conf/files.<machine>`: `#define <NAME> <0|1>`, plus
  `meta_features.h` naming every one of them. The plan has one edge per
  component (`MakeInc.def:78`) running `xnuhook --doconf`, which writes them
  itself: it feeds both masters, a `+<SYS>` marker and the masters again through
  the vendored `unifdef`, then does doconf's `sed` and `awk` attribute expansion
  in Rust, because csh, sed and awk are XNU host tools we do not ship. Outputs
  land in `<out>/config/<component>/`, the root the compile's
  `-include meta_features.h` (`osfmk/conf/Makefile.template:19`) resolves in.
  Measured on arm64 `RELEASE`: 17 headers for `osfmk`, `mach_assert.h` reading
  `#define MACH_ASSERT 0`; with `DEVELOPMENT` the same run reads
  `#define MACH_ASSERT 1`, so the attribute expansion selects rather than
  emitting a constant. With the headers in place `osfmk/kern/ast.c` moves past
  `mach_assert.h` and stops on the include roots, one header at a time:
  `<string.h>` needs `-I<src>/osfmk/libsa`; `<machine/types.h>` exists only as
  `bsd/machine/types.h` and `osfmk/libsa/machine/types.h`, so `-I<src>/bsd` is
  what makes it resolve; `<mach/task.h>` is the mig output, so its parent
  `<out>` has to be on the path. Two names looked like SDK only: `thread_urgency_t`
  (`osfmk/kern/machine.h:130`) is `osfmk/kern/sched_urgency.h:44` behind
  `#if defined(MACH_KERNEL_PRIVATE)` (`:32`), which osfmk's own template sets
  (`osfmk/conf/Makefile.template:19`), and `CPMU_PMC_COUNT`
  (`osfmk/arm64/cpc_arm64.h:48`) lives in files listed `optional
  config_cpu_counters` (`osfmk/conf/files.arm64:107`), which the source
  selection skips. So the SDK kernel include root `MakeInc.def:1231` names is
  not a blocker for the kernel plan, and nothing is vendored or invented for it.

The third pruned copy, `iokit/System/OSUnserializeXMLSharedImplementation.h`,
is not planned. Nothing in the kernel includes it: `iokit/System/Makefile`
installs its headers as System.framework private headers
(`INSTALL_SF_MI_LCL_LIST`), through `unifdef` with the flags configure derives
(`SFPINCFRAME_UNIFDEF`, `MakeInc.rule:305-309`). That copy goes into the
installhdrs plan (S05 step 7) with the other headers of that directory, once
configure exists (W1).

The Bison copies upstream ships are pruned from `Kernel/xnu` (`VENDORS`
`prune`). The hook reads that list and refuses to plan if one of its files
is in the tree `src` belongs to, which starts from the pruned tree, so a
patch brought it back. The request has no field for the tree root, but S01
runs the hook on `build/<target>/<name>/request.json` under it; the hook
requires that path and reads `Kernel/manifest.toml` and `VENDORS` from the
root it gives. Like rv, it takes the `VENDORS` entry whose `path` holds the
manifest's `source_root`; the grammars are planned from the top of the
vendored tree, so `source_root` must be that `path`.
Both files are the first `inputs` of the plan, so a change to either re-runs
the hook.

The parser output is not compiled yet. Both files include
`<libkern/c++/OSContainers.h>` and so `<libkern/c++/OSObject.h>`; checked
with the stage-0 clang for `x86_64-ravynos-macosx27.2` and
`arm64-ravynos-macosx27.2` (the vendor field changes no bytes, ADR-41), the kernel's defines and the libkern, osfmk, bsd,
iokit and `EXTERNAL_HEADERS` include directories, the compile needs, before
any of the parser's own code:

- `meta_features.h`, which every libkern file gets through `-include`
  (`libkern/conf/Makefile.template:19`) and which `config` writes
  (`SETUP/config/mkheaders.c:142`): planned, see the doconf step below;
- on arm64, the CPU and board defines configure derives: without them
  `osfmk/arm64/proc_reg.h:255` stops at `#error processor not supported`;
- `DriverKit/OSObject.h`, which `iig` (S10) generates from
  `iokit/DriverKit/OSObject.iig`;
- the mig headers of `osfmk/mach/*.defs`: generated, one pair of mig runs per
  interface — the kernel lists (`MIG_KUHDRS`, `MIG_KUSRC`, `MIG_KSHDRS`,
  `MIG_KSSRC`) and the user-side header lists (`MIG_UUHDRS`, `MIG_USHDRS`)
  together, because `mach/mach_interface.h` includes `<mach/clock_priv.h>`,
  which only `MIG_UUHDRS` names;
- the exported header layout (`EXPORT_HDRS`) beyond the six directories in
  `exporthdrs::DIRS` (`osfmk/libsa`, `bsd/sys`, `security`, `osfmk/mach`,
  `osfmk/machine`, `osfmk/kern`): the rest of `EXPINC_SUBDIRS`, whose
  Makefiles' conditionals are not modelled yet;
- clang's own headers: XNU compiles with `-nostdlibinc` and
  `EXTERNAL_HEADERS/stdarg.h` uses `#include_next <stdarg.h>`; rv's compile rule
  passes `-nostdlibinc` for Mach-O targets too (`Tools/rv/src/flags.rs`), so this
  one is closed — what is still missing is the stage-1 SDK's own headers.

Measured on arm64 `RELEASE` with the export layout, the mig headers, the
patch series' three headers, `CONFIG_DEFINES`, the Mach-O flags rv emits and
the syscall generator's two headers: libkern compiles 27 of 31 sources, bsd
132 of 148, osfmk 199 of 214, security 1 of 1 (359 of 394). `syscalls::generate`
runs the tree's `bsd/kern/makesyscalls.sh` over the unifdef'd
`bsd/kern/syscalls.master` and exports `sysproto.h` and `syscall.h` to
`EXPORT_HDRS/bsd/sys/`, so no kernel source stops on them; the host `sed`/`awk`
dependence GAP-41 records stays. `compile::sources` never plans
`osfmk/corecrypto` (or `osfmk/arm64/corecrypto`): those files are Apple's,
under the Internal Use License Agreement, and ADR-12 has BoringSSL's
`libcc_kext` stand in for them. The deletion is per entry:
`compile::CORECRYPTO_REPLACEMENTS` maps each Apple file to the `libcc_kext`
source that provides its symbols (`cc_clear.c`, `cc_cmp_safe.c` and
`cc_abort.c` to `misc/cc_misc.c`; `ccsha*` to `digest/sha2.c`; `cchmac*` to
`mac/hmac.c`; and so on), and an Apple crypto entry with no recorded
replacement stops the plan instead of being skipped. The compile's include
roots put `Kernel/libcc_kext/include` before `Kernel/xnu/EXTERNAL_HEADERS`, so
`<corecrypto/ccsha.h>` resolves to libcc_kext's header. `libcc_kext` is its own
manifest and plans as a static library. The frontier is `ipc_entry_bits_t` (9, the
kernel's user-type switch) and the `_ut` and `vm_addr_struct_t` signatures (7).

Apple's clang enables blocks by default, which is why XNU's
Makefiles never say `-fblocks` while `osfmk/kern/zalloc.h` and `lock_group.h`
use block types unconditionally; the flag goes in `Tools/rv/src/flags.rs`
beside `-nostdlibinc`, for Mach-O targets only. The four libkern sources that
still stop are two on `ipc_entry_bits_t` (`osfmk/ipc/ipc_entry.h:119`), one on
`DriverKit/OSObject.h` (the header `iig`, S10, generates) and one on the pruned
`os/firehose_buffer_private.h`.

The parsers also need edits beyond their header comments, which only the
compile can check:

- byacc's skeleton grows its stacks with `realloc(p, n)`, and both grammars
  define `realloc` as a three-argument macro. Closed: byacc is built with
  `Tools/toolchain/buildtools/byacc/patches/01-yaccpar-parenthesised-realloc.patch`,
  which writes the skeleton's two calls as `(realloc)(…)` the way the grammars
  already do, and `Tests/toolchain/byacc-realloc/run.sh` generates a parser from
  a grammar with that macro, compiles it, nests 1200 deep to force the stack to
  grow, and requires the unpatched skeleton to be refused;
- the skeleton's `<stdlib.h>`. Closed: `exporthdrs::EXTRA_MI` lays
  `osfmk/libsa/stdlib.h` out as `<out>/EXPORT_HDRS/osfmk/stdlib.h` beside
  `string.h`; the Makefile does not list it, but it is where the kernel
  declares the `malloc`, `realloc` and `free` the skeleton calls, and the
  vendored tree stays pristine. `clang_resolves_stdlib_h_under_nostdlibinc`
  proves `<stdlib.h>` resolves under `-nostdlibinc` with the layout and is
  `file not found` without it;
- the rest of the exported header layout. `bsd/sys` is laid out: the generated
  parser compiled against the layout now resolves `<sys/cdefs.h>` to
  `EXPORT_HDRS/bsd/sys/cdefs.h` (it was `'sys/cdefs.h' file not found` at
  `osfmk/libsa/string.h:52`) and stops at `bsd/sys/cdefs.h:947`,
  `'sys/_symbol_aliasing.h' file not found`. That header is generated —
  `bsd/sys/Makefile:284` lists it in `INSTALL_MI_GEN_LIST` and line 350 runs
  `bsd/sys/make_symbol_aliasing.sh` — so it is another of GAP-41's shell
  generators to rewrite; the copy edges do not name it and
  `exporthdrs::generated_exports` reports it. That script takes
  `$(SDKROOT)` and refuses to run without
  `$(SDKROOT)/usr/local/libexec/availability.pl`: its whole body is a
  version-gated list of `__DARWIN_ALIAS_STARTING_{MAC,IPHONE}_*` macros derived
  from `availability.pl --macosx` and `--ios`, and the tree has no
  `availability.pl` (WP1.5 cannot generate this header until ravynOS owns a
  version list to feed it). The XML grammar's `yyerror`
  macro is not a blocker: a grammar with the same `%pure_parser`,
  `YYPARSE_PARAM`/`YYLEX_PARAM` and
  `#define yyerror(s) OSUnserializeerror(STATE, (s))` generates and compiles
  under the vendored byacc with `clang++ -Werror`.

Not planned yet, all W1 work: the `makesyscalls.sh`,
`create-syscalls.pl` and `compile-syscalls.pl` generators, rewritten in Rust;
`version.c`, export lists and symbol sets; link and install. Compile is written
but switched off (`compile::COMPONENTS` is empty): with `osfmk/kern` unexported,
the arm64 board defines missing and one `DriverKit` header absent, a compile edge
fails the whole-tree build, and that build has to keep its documented
`E-NOT-BUILT` exit 3.

Errors. Each refusal starts with a code; the hook exits 1, and 2 on bad
usage. rv reports a failed hook run as `E-HOOK` and checks the plan itself
(`E-HOOK-PLAN`, `E-HOOK-DETERMINISM`); the codes below are the hook's own.

- `E-HOOK-REQUEST`: the request cannot be read, is not the S01 request
  (an unknown or missing field), does not lie at
  `build/<target>/<name>/request.json`, names a `config` other than
  `RELEASE` or `DEVELOPMENT`, or a `board` other than its target's (`none`
  on x86_64, `RVVIRT` on arm64).
- `E-HOOK-VERSION`: the request is not contract version 1.
- `E-HOOK-COMPONENT`: the request is for a component other than `xnu`.
- `E-HOOK-TOOL`: the request's `tools` has no `byacc` or no `unifdef`.
- `E-HOOK-MANIFEST`: `Kernel/manifest.toml` cannot be read, is not xnu's,
  has no `source_root`, or its `source_root` is not the vendored path.
- `E-HOOK-VENDORS`: `VENDORS` cannot be read, has no entry that pins
  `source_root`, or prunes a path outside the vendored tree.
- `E-PRUNED`: a file `VENDORS` prunes is in `src` (ADR-17).
- `E-HOOK-SOURCE`: a grammar is missing from `src`.
- `E-HOOK-PLAN`: the hook cannot find its own executable, create `out` or
  write `plan.json`.
- `E-HOOK-STEP`: `xnuhook --post` cannot read the grammar or the byacc
  output, finds no text in that output for the post-step to replace, or
  cannot write its output.
- `E-HOOK-EXPORT`: an export directory's Makefile uses a construct the
  evaluator does not model, exports headers mig generates, or lists a header
  the directory does not hold; or `xnuhook --export` cannot copy the header.
- `E-HOOK-DOCONF`: a master or a component's `conf/files` cannot be read,
  an `OPTIONS` entry is not `optional`, `unifdef` cannot run or fails, the
  `SYS` selects no line of the master, or `xnuhook --doconf` cannot write its
  outputs.

Test: `cargo test --locked` with the stage-1 byacc on `PATH` (or `BYACC` set);
it fails, rather than skipping, when no byacc is found. It runs every plan
edge, byacc, `xnuhook --post` and `xnuhook --export`, and compares the result
with the grammar's licence header and byacc's output, and the exported
header with the one in `src`; a `clang -H` check resolves `<string.h>`
through `EXPORT_HDRS` (`skipped` with a note when the host has no clang). The `VENDORS` lookup repeats rv's
(`vendors::pin_for`); both are tested against
`Tests/fixtures/vendors-pin.toml`. `Tools/ci/gates.sh` runs `rv build xnu`
for both targets.
