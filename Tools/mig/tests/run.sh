#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# Every mig test against one mig: `rv test mig` runs this with the stage-1 mig
# that Tools/toolchain/buildtools.sh builds from Tools/mig.
#
# usage: run.sh [path/to/mig]   (default: the stage-1 mig)
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
MIG=${1:-$("$HERE/../../toolchain/buildtools.sh" --print-bin)/mig}

for t in golden arch depfile; do
	bash "$HERE/$t.sh" "$MIG"
done
echo "mig tests: all passed"
