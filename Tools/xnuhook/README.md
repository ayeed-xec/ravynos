<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# xnuhook

The build hook of the `xnu` component (SYSTEM-DESIGN.md S05). It follows the
S01 hook contract, version 1: `xnuhook --request <request.json>` writes
`<out>/plan.json` and runs nothing itself. `rv build xnu -t <target>` builds
it for `host`, runs it twice on `build/<target>/xnu/request.json`, builds the
plan's edges with ninja and exits 3 with `E-NOT-BUILT S05`, because the plan
links no kernel.

State: incomplete. The plan holds one step today:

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
with the stage-0 clang for `x86_64-apple-macosx27.2` and
`arm64-apple-macosx27.2`, the kernel's defines and the libkern, osfmk, bsd,
iokit and `EXTERNAL_HEADERS` include directories, the compile needs, before
any of the parser's own code:

- `meta_features.h`, which every libkern file gets through `-include`
  (`libkern/conf/Makefile.template:19`) and which `config` writes
  (`SETUP/config/mkheaders.c:142`), so `xnu-config` must run first;
- on arm64, the CPU and board defines configure derives: without them
  `osfmk/arm64/proc_reg.h:255` stops at `#error processor not supported`;
- `DriverKit/OSObject.h`, which `iig` (S10) generates from
  `iokit/DriverKit/OSObject.iig`;
- the mig headers of `osfmk/mach/*.defs`: `mach/clock.h`,
  `mach/clock_priv.h`, `mach/host_priv.h`, `mach/host_security.h`,
  `mach/mach_host.h`, `mach/mach_port.h`, `mach/processor.h`,
  `mach/processor_set.h`, `mach/task.h`, `mach/thread_act.h`,
  `mach/vm_map.h`, `mach/upl.h` and the `*_server.h` files;
- the exported header layout (`EXPORT_HDRS`): `<string.h>`, for one, is
  `osfmk/libsa/string.h`;
- clang's own headers: XNU compiles with `-nostdlibinc` and
  `EXTERNAL_HEADERS/stdarg.h` uses `#include_next <stdarg.h>`, but rv's
  compile rule passes `-nostdinc`, which drops them;
- an include order that keeps user headers out: rv's compile rule puts
  `-Isysroot/usr/include` before a plan's flags, so the user sysroot would
  be searched before the kernel's own headers.

The parsers also need edits beyond their header comments, which only the
compile can check:

- byacc's skeleton grows its stacks with `realloc(p, n)`, and both grammars
  define `realloc` as a three-argument macro, so the output does not compile
  as generated;
- the skeleton's `<stdlib.h>` is not a header the kernel compile exports;
- the XML grammar redefines `yyerror` as a macro, which byacc's
  `YYERROR_DECL` then expands.

Not planned yet, all W1 work: configure (doconf's MASTER selection, `unifdef`
and attribute expansion); `xnu-config` per component; the `makesyscalls.sh`,
`create-syscalls.pl` and `compile-syscalls.pl` generators, rewritten in Rust;
mig over the kernel `.defs`; `version.c`, export lists and symbol sets; the
exported headers; compile, link and install.

Test: `cargo test --locked` with the stage-1 byacc on `PATH` (or `BYACC` set);
it fails, rather than skipping, when no byacc is found. It runs every plan
edge, byacc and `xnuhook --post`, and compares the result with the grammar's
licence header and byacc's output. The `VENDORS` lookup repeats rv's
(`vendors::pin_for`); both are tested against
`Tests/fixtures/vendors-pin.toml`. `Tools/ci/gates.sh` runs `rv build xnu`
for both targets.
