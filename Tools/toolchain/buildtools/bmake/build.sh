#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors

# Build bmake from its fetched tree with clang alone (SYSTEM-DESIGN.md S02):
# no configure, no boot-strap, no make. Called as
#   bash bmake/build.sh <src-dir> <out-binary> <obj-dir>
# the same contract as byacc/build.sh.
#
# The one thing configure would have done — config.h — is checked in next to
# this script (bmake/config.h) and copied into the object directory; its
# derivation is recorded in Tools/toolchain/bmake/_PROVENANCE. _PATH_DEFSYSPATH
# is baked to the tree's mk/, without which bmake refuses to start ("no system
# rules (sys.mk)"), and `-m mk` is stamped onto the binary through the
# MAKEFLAGS-style env var the sources read at startup (main.c: emake_sysmk).

set -euo pipefail

if [ "$#" -ne 3 ]; then
	echo "usage: $0 <src-dir> <out-binary> <obj-dir>" >&2
	exit 2
fi

src=$1
out=$2
obj=$3

[ -f "$src/main.c" ] || { echo "error: $src is missing; fetch the tree first (fetch.sh)" >&2; exit 1; }
[ -f "$src/mk/sys.mk" ] || { echo "error: $src/mk/sys.mk is missing; the mk/ directory is what makes bmake usable without -r" >&2; exit 1; }

if [ -e "$out" ]; then
	echo "error: $out exists; build into a new directory" >&2
	exit 1
fi
mkdir -p "$(dirname "$out")" "$obj"

cp "$(dirname "$0")/config.h" "$obj/config.h"

CFLAGS="-O2 -g0 -fuse-ld=lld -ffile-prefix-map=$src=/bmake -ffile-prefix-map=$obj=/bmake-obj -I$src -I$src/lst.lib -I$obj -DHAVE_CONFIG_H"

# make.h:467 defines `FILE *debug_file` in a header every unit includes; the
# 2020 upstream still built because C compilers merged common blocks. Clang's
# default is -fno-common, so build the way upstream effectively did.
objs=()
for c in "$src"/*.c "$src"/lst.lib/*.c; do
	o="$obj/$(basename "${c%.c}").o"
	objs+=("$o")
	clang $CFLAGS -fcommon -c "$c" -o "$o"
done

clang $CFLAGS -fcommon "${objs[@]}" -o "$out"

# -m mk makes the sys.mk directory the one this build proved, so the binary is
# self-contained: no install step, no global default path. The wrapper names
# the real binary absolutely, because bmake runs from whatever directory a
# Makefile is in.
wrapper="$obj/bmake-real"
mv "$out" "$wrapper"
wrapper=$(cd "$(dirname "$wrapper")" && pwd)/$(basename "$wrapper")
mk=$(cd "$src/mk" && pwd)
cat > "$out" <<EOF
#!/bin/bash
exec "$wrapper" -m "$mk" "\$@"
EOF
chmod +x "$out"
