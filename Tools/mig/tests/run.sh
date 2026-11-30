#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Every mig test against one mig: `rv test mig` runs this with the stage-1 mig
# that Tools/toolchain/buildtools.sh builds from Tools/mig.
#
# usage: run.sh [path/to/mig]   (default: the stage-1 mig)
#
# Each run's files go to a new build/mig-tests.* in the tree, one directory per
# test, left for inspection (AGENTS.md: nothing here deletes files).
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
MIG=${1:-$("$ROOT/Tools/toolchain/buildtools.sh" --print-bin)/mig}

mkdir -p "$ROOT/build"
RUN=$(mktemp -d "$ROOT/build/mig-tests.XXXXXX")
for t in golden arch depfile; do
	bash "$HERE/$t.sh" --work "$RUN/$t" "$MIG"
done
echo "mig tests: all passed"
