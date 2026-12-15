#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Negative fixtures: each one must make `rv graph` fail with the named error code,
# so a gate that silently passes cannot look green (SYSTEM-DESIGN.md 2.7, GAP-33).
#
# Each run writes its cases to a new directory under rv-tests/ in RV_BUILD_DIR
# (default: the generated build/) and deletes nothing (AGENTS.md), so runs
# accumulate there.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
RV=${RV:-"${CARGO_TARGET_DIR:-$ROOT/Tools/rv/target}/debug/rv"}
BUILD=${RV_BUILD_DIR:-$ROOT/build}
mkdir -p "$BUILD/rv-tests"
WORK=$(mktemp -d "$BUILD/rv-tests/negative.XXXXXX")

passed=0
failed=0

ok() {
    passed=$((passed + 1))
}

bad() {
    echo "FAIL: $1" >&2
    failed=$((failed + 1))
}

# case_with_tree <name> <expected code> <tree>
case_expect_tree_failure() {
    local name=$1 code=$2 tree=$3
    if (cd "$tree" && "$RV" graph) >"$WORK/out" 2>&1; then
        bad "$name: rv graph accepted an invalid tree"
        return
    fi
    if grep -q -- "$code" "$WORK/out"; then
        ok
    else
        bad "$name: expected $code, got: $(head -1 "$WORK/out")"
    fi
}

# case <name> <expected code> <component dir> <manifest body>
case_expect_failure() {
    local name=$1 code=$2 dir=$3 body=$4
    local tree="$WORK/$name"
    mkdir -p "$tree/$dir"
    printf '%s\n' "$body" >"$tree/$dir/manifest.toml"
    case_expect_tree_failure "$name" "$code" "$tree"
}

# Two components claim the same name; the second must not silently replace the first.
mkdir -p "$WORK/duplicate-name/apps/b"
printf '%s\n' 'name = "same"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]' >"$WORK/duplicate-name/apps/b/manifest.toml"

case_expect_failure duplicate-name E-DUP-NAME apps/a 'name = "same"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]'

case_expect_failure name-traversal E-SCHEMA apps/a 'name = "../../escape"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]'

case_expect_failure unknown-key E-UNKNOWN-KEY apps/a 'name = "a"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]
frobnicate = true'

case_expect_failure missing-license E-SCHEMA apps/a 'name = "a"
layer = "apps"
kind = "executable"
state = "experimental"
sources = ["main.c"]'

# A foundation component may not depend on a framework (02-architecture.md, layer table).
mkdir -p "$WORK/layer-violation/foundation/base"
printf '%s\n' 'name = "base"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["src/**.c"]
deps.internal = ["fw"]' >"$WORK/layer-violation/foundation/base/manifest.toml"

case_expect_failure layer-violation E-LAYER frameworks/fw 'name = "fw"
layer = "frameworks"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["src/**.c"]
deps.internal = []'

# --forbid reports each fenced edge instead of stopping at the first one.
status=0
(cd "$WORK/layer-violation" && "$RV" graph --forbid) >"$WORK/out" 2>&1 || status=$?
if [ "$status" -eq 1 ] && grep -q 'base (foundation) -> fw (frameworks)' "$WORK/out"; then
    ok
else
    bad "--forbid: expected the rejected edge and exit 1, got: $(head -1 "$WORK/out")"
fi

# Two components in one layer that depend on each other are a cycle, not an order:
# a same-layer edge is legal only while the graph stays acyclic.
mkdir -p "$WORK/same-layer-cycle/foundation/a"
printf '%s\n' 'name = "a"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["src/**.c"]
deps.internal = ["b"]' >"$WORK/same-layer-cycle/foundation/a/manifest.toml"

case_expect_failure same-layer-cycle E-CYCLE foundation/b 'name = "b"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["src/**.c"]
deps.internal = ["a"]'

# deps.upward links to a component that depends on this one (S01): never to
# itself, and never to one that does not reach it through deps.internal.
case_expect_failure upward-self E-DEP-UPWARD foundation/lo 'name = "lo"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["lo.c"]
deps.upward = ["lo"]'

mkdir -p "$WORK/upward-unrelated/foundation/other"
printf '%s\n' 'name = "other"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["other.c"]' >"$WORK/upward-unrelated/foundation/other/manifest.toml"
case_expect_failure upward-unrelated E-DEP-UPWARD foundation/lo 'name = "lo"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["lo.c"]
deps.upward = ["other"]'

# A command whose tool is not built yet must exit 3 with E-NOT-BUILT <Sxx>, which
# callers can tell from an ordinary failure (S01 done-when 1). `symbolicate` is
# the one still unbuilt; `kernelcache` now answers with an ordinary usage error.
mkdir -p "$WORK/not-built"
status=0
(cd "$WORK/not-built" && "$RV" symbolicate) >"$WORK/out" 2>&1 || status=$?
if [ "$status" -ne 3 ]; then
    bad "not-built: rv symbolicate exited $status, expected 3"
elif ! grep -q -- "E-NOT-BUILT S34" "$WORK/out"; then
    bad "not-built: expected E-NOT-BUILT S34, got: $(head -1 "$WORK/out")"
else
    ok
fi

# A built command is not mistaken for one of those: `kernelcache` without an
# output is a usage error, not E-NOT-BUILT.
status=0
(cd "$WORK/not-built" && "$RV" kernelcache) >"$WORK/out" 2>&1 || status=$?
if [ "$status" -ne 1 ]; then
    bad "not-built: rv kernelcache exited $status, expected 1 (E-USAGE)"
elif grep -q -- "E-NOT-BUILT" "$WORK/out"; then
    bad "not-built: rv kernelcache still reports E-NOT-BUILT"
else
    ok
fi

# case_with_source <name> <expected code> <component dir> <manifest body>
#                   <source path> <source text>
case_with_source() {
    local name=$1 code=$2 dir=$3 body=$4 src=$5 text=$6
    local tree="$WORK/$name"
    mkdir -p "$tree/$dir" "$tree/$(dirname "$src")"
    printf '%s\n' "$body" >"$tree/$dir/manifest.toml"
    printf '%s\n' "$text" >"$tree/$src"
    if (cd "$tree" && "$RV" graph) >"$WORK/out" 2>&1; then
        bad "$name: rv graph accepted an invalid tree"
        return
    fi
    if grep -q -- "$code" "$WORK/out"; then
        ok
    else
        bad "$name: expected $code, got: $(head -1 "$WORK/out")"
    fi
}

# A file we write must carry its SPDX licence in a header (SYSTEM-DESIGN.md S01).
case_with_source missing-spdx E-NO-SPDX apps/bare 'name = "bare"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]' apps/bare/main.c '/* no licence header here */
int main(void) { return 0; }'

# A copyleft identifier is not on the ADR-24 allowlist.
case_with_source gpl-header E-LICENSE apps/copyleft 'name = "copyleft"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]' apps/copyleft/main.c '// SPDX-License-Identifier: GPL-2.0-or-later
int main(void) { return 0; }'

# A Darwin target must never see a header that exists only on the build host:
# the include path is the target sysroot, not /usr/include (S01, GAP-06).
mkdir -p "$WORK/host-header-leak/apps/leak/include"
printf '%s\n' 'name = "leak"
layer = "apps"
kind = "dylib"
license = "BSD-2-Clause"
state = "experimental"
sources = ["include/**.h"]
deps.internal = []

[exports]
headers = ["include/**.h"]' >"$WORK/host-header-leak/apps/leak/manifest.toml"
printf '%s\n' '/* SPDX-License-Identifier: BSD-2-Clause */
#include <linux/types.h>' >"$WORK/host-header-leak/apps/leak/include/leak.h"
case_expect_tree_failure host-header-leak E-HOST-HEADER "$WORK/host-header-leak"

# A component may include only its own headers and those exported by the
# dependencies it declares (S01 include scan, GAP-06).
mkdir -p "$WORK/undeclared-include/foundation/liba/include" \
    "$WORK/undeclared-include/apps/app"
printf '%s\n' 'name = "liba"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["include/**.h"]
deps.internal = []

[exports]
headers = ["include/**.h"]' >"$WORK/undeclared-include/foundation/liba/manifest.toml"
printf '%s\n' '/* SPDX-License-Identifier: BSD-2-Clause */
#define A 1' >"$WORK/undeclared-include/foundation/liba/include/a.h"
printf '%s\n' 'name = "app"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]
deps.internal = []' >"$WORK/undeclared-include/apps/app/manifest.toml"
printf '%s\n' '// SPDX-License-Identifier: BSD-2-Clause
#include <a.h>' >"$WORK/undeclared-include/apps/app/main.c"
case_expect_tree_failure undeclared-include E-UNDECLARED-DEP "$WORK/undeclared-include"

# A Darwin-target link that emits ELF must fail the build with E-FORMAT (S02
# Mach-O assertion). The manifest's per-target cflags compile ELF objects and
# a fixture ld64.lld first on PATH links them with ld.lld, as a misconfigured
# toolchain would; nothing writes the output but the link.
tree="$WORK/elf-output"
mkdir -p "$tree/foundation/elf" "$tree/bin"
printf '%s\n' 'name = "elf"
layer = "foundation"
kind = "dylib"
license = "BSD-2-Clause"
state = "working"
sources = ["lib.c"]

[flags.x86_64-ravynos]
cflags = ["--target=x86_64-unknown-linux-gnu"]' >"$tree/foundation/elf/manifest.toml"
printf '%s\n' '// SPDX-License-Identifier: BSD-2-Clause
int elf_output(void) { return 0; }' >"$tree/foundation/elf/lib.c"
cat >"$tree/bin/ld64.lld" <<'LINKER'
#!/bin/sh
out= objs=
while [ "$#" -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    *.o) objs="$objs $1" ;;
    esac
    shift
done
exec ld.lld -shared -o "$out" $objs
LINKER
chmod +x "$tree/bin/ld64.lld"
if PATH="$tree/bin:$PATH" "$RV" --root "$tree" build -t x86_64-ravynos >"$WORK/out" 2>&1; then
    bad "elf-output: rv build accepted an ELF dylib for x86_64-ravynos"
elif grep -q -- "E-FORMAT" "$WORK/out" && [ -f "$tree/build/x86_64-ravynos/elf/libelf.dylib" ]; then
    ok
else
    bad "elf-output: expected E-FORMAT after the link, got: $(tail -1 "$WORK/out")"
fi

# A component that links must have something to link: one whose sources are
# only headers would otherwise leave no artifact behind a green build.
tree="$WORK/empty-link"
mkdir -p "$tree/apps/empty"
printf '%s\n' 'name = "empty"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["empty.h"]' >"$tree/apps/empty/manifest.toml"
printf '%s\n' '/* SPDX-License-Identifier: BSD-2-Clause */' >"$tree/apps/empty/empty.h"
if "$RV" --root "$tree" build -t x86_64-ravynos >"$WORK/out" 2>&1; then
    bad "empty-link: rv build accepted an executable with nothing to link"
elif grep -q -- "E-SCHEMA: empty: kind 'executable' links its objects" "$WORK/out"; then
    ok
else
    bad "empty-link: expected E-SCHEMA, got: $(tail -1 "$WORK/out")"
fi

# Until crt1 and libSystem exist (GAP-07) a Darwin executable enters at
# __start; one that defines only main must fail with rv's own code rather
# than a bare linker error.
tree="$WORK/no-entry"
mkdir -p "$tree/apps/main-only"
printf '%s\n' 'name = "main-only"
layer = "apps"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = ["main.c"]' >"$tree/apps/main-only/manifest.toml"
printf '%s\n' '// SPDX-License-Identifier: BSD-2-Clause
int main(void) { return 0; }' >"$tree/apps/main-only/main.c"
if "$RV" --root "$tree" build -t x86_64-ravynos >"$WORK/out" 2>&1; then
    bad "no-entry: rv build linked an executable without __start"
elif grep -q -- "E-ENTRY" "$WORK/out"; then
    ok
else
    bad "no-entry: expected E-ENTRY, got: $(tail -1 "$WORK/out")"
fi

# A hook must write the same plan for the same request (S01 hook contract);
# rv runs it twice and compares the bytes. This hook is a real host-tool crate
# that rv builds with cargo, and it stamps the time into its plan.
tree="$WORK/hook-nondeterministic"
mkdir -p "$tree/tools/flaky/src" "$tree/kernel/k"
cp -R "$ROOT/.cargo" "$tree/.cargo"
printf '%s\n' 'name = "flaky"
layer = "build-toolchain"
kind = "host-tool"
license = "BSD-2-Clause"
state = "experimental"
cargo = "Cargo.toml"
sources = ["src/**.rs"]' >"$tree/tools/flaky/manifest.toml"
printf '%s\n' '[package]
name = "flaky"
version = "0.1.0"
edition = "2021"' >"$tree/tools/flaky/Cargo.toml"
printf '%s\n' 'version = 4

[[package]]
name = "flaky"
version = "0.1.0"' >"$tree/tools/flaky/Cargo.lock"
printf '%s\n' '// SPDX-License-Identifier: BSD-2-Clause
use std::time::{SystemTime, UNIX_EPOCH};

fn main() {
    let request = std::env::args().nth(2).expect("--request <path>");
    let out = std::path::Path::new(&request).parent().unwrap();
    let now = SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos();
    let plan = format!("{{\"version\": 1, \"inputs\": [\"/{now}\"], \"generate\": [], \"compile\": [], \"link\": [], \"install\": []}}\n");
    std::fs::write(out.join("plan.json"), plan).unwrap();
}' >"$tree/tools/flaky/src/main.rs"
printf '%s\n' 'name = "k"
layer = "kernel"
kind = "executable"
license = "BSD-2-Clause"
state = "experimental"
sources = []
hook = "tools/flaky"' >"$tree/kernel/k/manifest.toml"
if "$RV" --root "$tree" build -t x86_64-ravynos k >"$WORK/out" 2>&1; then
    bad "hook-nondeterministic: rv build accepted a hook whose plan changes"
elif grep -q -- "E-HOOK-DETERMINISM" "$WORK/out"; then
    ok
else
    bad "hook-nondeterministic: expected E-HOOK-DETERMINISM, got: $(tail -1 "$WORK/out")"
fi

echo "rv negative tests: $passed passed, $failed failed"
[ "$failed" -eq 0 ]
