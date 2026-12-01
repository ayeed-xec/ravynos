#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
#
# WP0.5: a gate that cannot fail proves nothing, so each gate is planted with
# the defect it exists to catch, in a throwaway git tree of its own. Every gate
# resolves its root from its own path, which is what lets it run there.
set -uo pipefail

root=$(CDPATH="" cd -- "$(dirname -- "$0")/../.." && pwd)
# A fresh directory per run, under RV_BUILD_DIR when it is set; it is kept, so
# a failed run can be read afterwards (AGENTS.md). Every file the cases below
# rewrite or remove lives in it.
base=${RV_BUILD_DIR:-$root/build}/planted
mkdir -p "$base" || exit 1
work=$(mktemp -d "$base/run.XXXXXX") || exit 1

passed=0
failed=0
notice=0

ok() {
	passed=$((passed + 1))
	echo "ok: $1"
}

bad() {
	failed=$((failed + 1))
	echo "FAIL: $1" >&2
}

note() {
	notice=$((notice + 1))
	echo "notice: $1"
}

# fresh <name> <gate>: a git tree holding a copy of one gate and of the
# licence policy and VENDORS reader it sources.
fresh() {
	local d=$work/$1
	mkdir -p "$d/Tools/ci" "$d/Tools/mig/scanner" "$d/Boot"
	cp "$root/Tools/ci/$2" "$d/Tools/ci/$2"
	cp "$root/Tools/ci/licence-policy.sh" "$root/Tools/ci/licence-policy.txt" \
		"$root/Tools/ci/vendors.sh" "$d/Tools/ci/"
	# The host-tool gate also fails when the hand-written lexer is gone, which
	# would make every other plant pass on the wrong error.
	printf '// SPDX-License-Identifier: BSD-2-Clause\n' >"$d/Tools/mig/scanner/lexxer.c"
	git init -q "$d"
	git -C "$d" config user.email tests@ravynos.invalid
	git -C "$d" config user.name tests
	printf '%s\n' "$d"
}

commit_all() {
	git -C "$1" add -A
	git -C "$1" commit -qm fixture
}

# expect_clean <gate> <name>: exit 0, so the plant below is the only difference.
expect_clean() {
	local gate=$1 name=$2
	shift 2
	if "$gate" "$@" >"$work/out" 2>&1; then ok "$name"; else
		bad "$name: clean tree rejected"
		cat "$work/out" >&2
	fi
}

# expect_caught <gate> <name> <file that must be named> [<gate argument>...]:
# non-zero exit and the planted file named in the message.
expect_caught() {
	local gate=$1 name=$2 planted=$3
	shift 3
	if "$gate" "$@" >"$work/out" 2>&1; then
		bad "$name: the planted defect was accepted"
	elif ! grep -qF "$planted" "$work/out"; then
		bad "$name: failed but never named $planted"
		cat "$work/out" >&2
	else
		ok "$name"
	fi
}

test_host_tool_gate() {
	local d
	d=$(fresh host check-host-tools.sh)
	mkdir -p "$d/Tools/mig/scanner" "$d/Boot"
	cp "$root/Tools/mig/scanner/lexxer.c" "$d/Tools/mig/scanner/"
	printf '#!/bin/bash\necho building\n' >"$d/Boot/good.sh"
	commit_all "$d"
	expect_clean "$d/Tools/ci/check-host-tools.sh" "host-tool gate passes a clean tree"

	printf '#!/bin/bash\ngcc -o out in.c\n' >"$d/Boot/planted.sh"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-host-tools.sh" "host-tool gate catches gcc" Boot/planted.sh

	# The gate scans for command position, so the planted file is written with
	# the program name supplied rather than spelled out in this line.
	# shellcheck disable=SC2016 # the planted file needs a literal $(...) body
	printf '#!/bin/bash\nout=$(%s -n 1p in.txt)\n' sed >"$d/Boot/planted.sh"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-host-tools.sh" "host-tool gate catches sed" Boot/planted.sh
	rm -f "$d/Boot/planted.sh"

	# The build files were never scanned before: a literal pathspec matches only
	# the repository root, so the gate has to name them with glob magic.
	mkdir -p "$d/Tools/sub"
	printf 'all:\n\tgcc -o out in.c\n' >"$d/Tools/sub/Makefile"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-host-tools.sh" "host-tool gate catches a Tools/ Makefile that runs gcc" Tools/sub/Makefile
	rm -f "$d/Tools/sub/Makefile"

	printf 'FROM ubuntu:24.04\nRUN apt-get update\n' >"$d/Tools/sub/Containerfile"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-host-tools.sh" "host-tool gate catches apt-get in an unnamed Containerfile" Tools/sub/Containerfile
	rm -f "$d/Tools/sub/Containerfile"

	# The GAP-63 exemption is gone with the sed: a stage-1 script that reaches
	# for it is caught like any other.
	mkdir -p "$d/Tools/toolchain/llvm"
	# shellcheck disable=SC2016 # the planted file needs a literal $(...) body
	printf '#!/bin/bash\npin=$(%s -n 1p in.txt)\n' sed >"$d/Tools/toolchain/llvm/key.sh"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-host-tools.sh" \
		"host-tool gate catches sed in a stage-1 script" Tools/toolchain/llvm/key.sh
	# shellcheck disable=SC2016 # the planted file needs a literal $(...) body
	printf '#!/bin/bash\nout=$(%s -n 1p in.txt)\n' sed >"$d/Tools/toolchain/planted.sh"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-host-tools.sh" "host-tool gate still catches sed beside it" Tools/toolchain/planted.sh
}

# reported <path>: the line numbers of <path> the last gate run named.
reported() {
	grep -oE "^$1:[0-9]+:" "$work/out" | cut -d: -f2
}

# Tests/gates/host-tool-plants.txt holds the files. Each caught file goes into
# the tree alone and must have every line reported, so a form the gate misses
# cannot hide behind another it catches on the same run.
test_host_tool_forms() {
	local d held line verdict path n missed
	local -a caught=()
	d=$(fresh forms check-host-tools.sh)
	held=$work/forms-held
	path=""
	while IFS= read -r line; do
		case $line in
		'== '*)
			read -r _ verdict path <<<"$line"
			if [ "$verdict" = caught ]; then
				caught+=("$path")
				path=$held/$path
			else
				path=$d/$path
			fi
			mkdir -p "$(dirname "$path")"
			: >"$path"
			;;
		*) [ -z "$path" ] || printf '%s\n' "$line" >>"$path" ;;
		esac
	done <"$root/Tests/gates/host-tool-plants.txt"
	commit_all "$d"
	expect_clean "$d/Tools/ci/check-host-tools.sh" "host-tool gate passes messages, case patterns and name lists"

	for path in "${caught[@]}"; do
		mkdir -p "$(dirname "$d/$path")"
		cp "$held/$path" "$d/$path"
		commit_all "$d"
		"$d/Tools/ci/check-host-tools.sh" >"$work/out" 2>&1
		missed=$(comm -23 <(seq 1 "$(wc -l <"$d/$path")" | sort) <(reported "$path" | sort -u) | sort -n)
		if [ -n "$missed" ]; then
			for n in $missed; do
				bad "host-tool gate missed $path:$n: $(head -n "$n" "$d/$path" | tail -n 1)"
			done
		else
			ok "host-tool gate reports every line of $path"
		fi
		rm -f "$d/$path"
	done
}

test_spdx_gate() {
	local d f gate
	d=$(fresh spdx check-spdx.sh)
	gate=$d/Tools/ci/check-spdx.sh
	printf '# SPDX-License-Identifier: BSD-2-Clause\nLICENSE\nTests/fixtures/mig/golden/stubUser.c\n' \
		>"$d/Tools/ci/spdx-exempt.txt"
	printf 'BSD 2-Clause License\n' >"$d/LICENSE"
	mkdir -p "$d/Tests/fixtures/mig/golden"
	printf '/* stub generated by mig */\n' >"$d/Tests/fixtures/mig/golden/stubUser.c"
	printf '// SPDX-License-Identifier: BSD-2-Clause\nint main(void) { return 0; }\n' >"$d/main.c"
	# APSL 1.0 and 2.0 are allowed (ADR-22); Apple's own files carry them.
	printf '/*\n * SPDX-License-Identifier: APSL-2.0\n */\n' >"$d/apsl.h"
	commit_all "$d"
	expect_clean "$gate" "SPDX gate passes licensed files, an APSL-2.0 header and the exempt ones"

	printf 'int main(void) { return 0; }\n' >"$d/main.c"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate catches a missing header" main.c
	printf '// SPDX-License-Identifier: BSD-2-Clause\nint main(void) { return 0; }\n' >"$d/main.c"

	printf 'int helper(void) { return 0; }\n' >"$d/Tests/fixtures/mig/golden/helper.c"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate catches a missing header beside mig's golden stubs" Tests/fixtures/mig/golden/helper.c
	rm -f "$d/Tests/fixtures/mig/golden/helper.c"

	# GAP-57: the gate used to look only at a list of extensions, so a
	# document, an assembly file or a linker script went unread.
	for f in Docs/notes.md Boot/start.S Boot/kernel.ld; do
		mkdir -p "$d/${f%/*}"
		printf 'no licence here\n' >"$d/$f"
		commit_all "$d"
		expect_caught "$gate" "SPDX gate catches a missing header in ${f##*.}" "$f"
		rm -f "$d/$f"
	done

	printf '<!-- SPDX-License-Identifier: GPL-2.0-only -->\n<svg/>\n' >"$d/Docs/diagram.svg"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses a copyleft header" Docs/diagram.svg
	rm -f "$d/Docs/diagram.svg"

	# An exemption waives the header, not the licence: a header the file has
	# is judged, and without one a GPL text is refused.
	printf '#!/bin/sh\n# SPDX-License-Identifier: GPL-2.0-only\n' >"$d/LICENSE"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate judges the header of an exempt file" "LICENSE: SPDX licence"
	printf 'Preamble\n\n    GNU General Public License\n' >"$d/LICENSE"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses a GPL text in an exempt file" "licence text names GPL"
	# The cases license.rs's unit test holds: the LGPL-2.0 and CC BY-SA 4.0
	# titles, and GPL-2.0's preamble, which names the Library GPL as well.
	printf '    GNU LIBRARY GENERAL PUBLIC LICENSE\n    Version 2, June 1991\n' >"$d/LICENSE"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses an LGPL-2.0 text" "licence text names LGPL"
	printf 'Attribution-ShareAlike 4.0 International Public License\n' >"$d/LICENSE"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses a CC BY-SA 4.0 text" "licence text names CC-BY-SA"
	printf 'GNU GENERAL PUBLIC LICENSE\n\n(Some other Free Software Foundation software is covered by\nthe GNU Library General Public License instead.)\n' >"$d/LICENSE"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate names every family a text holds" "licence text names LGPL, GPL"
	printf 'BSD 2-Clause License\n' >"$d/LICENSE"

	# rv reads the same bytes: a NUL in the window is refused, not dropped,
	# and the two header lines must end within the first 8192 bytes.
	printf '// SPDX-License-Identifier: BSD-2-Clause\n\0int x;\n' >"$d/nul.c"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses a NUL in the header window" "nul.c: a NUL byte"
	rm -f "$d/nul.c"
	{
		printf '// '
		printf 'x%.0s' {1..8192}
		printf '\n// SPDX-License-Identifier: BSD-2-Clause\n'
	} >"$d/long.c"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses a header past 8192 bytes" "long.c: the first 2 lines"
	rm -f "$d/long.c"
	commit_all "$d"

	# A git that cannot list the files must not read as a clean tree.
	if GIT_DIR=/nonexistent "$gate" >"$work/out" 2>&1; then
		bad "SPDX gate passed with no file list from git"
	elif ! grep -qF 'git ls-files failed' "$work/out"; then
		bad "SPDX gate failed without git ls-files but never said so"
		cat "$work/out" >&2
	else
		ok "SPDX gate fails when git ls-files fails"
	fi

	# An exemption that outlives its file would cover whatever lands there next.
	rm -f "$d/LICENSE"
	commit_all "$d"
	expect_caught "$gate" "SPDX gate refuses an exemption with no file" LICENSE
}

test_format_gate() {
	local d pin have
	d=$(fresh format check-format.sh)
	cp "$root/Tools/ci/Containerfile" "$d/Tools/ci/"
	cp "$root/.clang-format" "$d/"
	printf 'int f(int x){return x*2;}\n' >"$d/main.c"
	clang-format -i "$d/main.c"
	commit_all "$d"

	pin=$(grep -oE 'clang-format-[0-9]+' "$root/Tools/ci/Containerfile" | head -n1)
	pin=${pin##*-}
	have=$(clang-format --version)
	have=${have##*version }
	have=${have%%.*}
	if [ "$pin" != "$have" ]; then
		# The gate refuses a formatter the image does not pin, and that refusal
		# is itself worth proving here; the formatting plant runs in the image.
		expect_caught "$d/Tools/ci/check-format.sh" "format gate refuses clang-format $have (image pins $pin)" Containerfile
		note "formatting plant runs in the gate image, where clang-format $pin is installed"
		return 0
	fi

	expect_clean "$d/Tools/ci/check-format.sh" "format gate passes a formatted file"

	printf 'int g(int x) {\n        return x;\n}\n' >"$d/main.c"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-format.sh" "format gate catches an unformatted file" main.c
	clang-format -i "$d/main.c"

	mkdir -p "$d/Tools/rv/src"
	printf 'fn main() {\n    println!("{}", 1);\n}\n' >"$d/Tools/rv/src/main.rs"
	commit_all "$d"
	expect_clean "$d/Tools/ci/check-format.sh" "format gate passes a formatted Rust file"
	printf 'fn main(){println!("{}",1);}\n' >"$d/Tools/rv/src/main.rs"
	commit_all "$d"
	expect_caught "$d/Tools/ci/check-format.sh" "format gate catches a rustfmt diff" Tools/rv/src/main.rs
}

# commit <dir> <author> <message>: one empty commit; prints its hash.
commit() {
	git -C "$1" -c user.name="${2% <*}" -c user.email="${2##*<}" commit -q --allow-empty -m "$3"
	git -C "$1" rev-parse HEAD
}

test_commit_gate() {
	local d gate base sha me='Some One <one@ravynos.invalid' message
	d=$(fresh commits check-commit-subjects.sh)
	gate=$d/Tools/ci/check-commit-subjects.sh
	commit_all "$d"
	base=$(git -C "$d" rev-parse HEAD)

	if "$gate" "$base..HEAD" >"$work/out" 2>&1 && grep -qF 'holds no commit' "$work/out"; then
		ok "commit gate says when the range is empty"
	else
		bad "commit gate: an empty range was not reported as empty"
		cat "$work/out" >&2
	fi
	if "$gate" "nosuchref..HEAD" >"$work/out" 2>&1; then
		bad "commit gate: a range git cannot read passed"
	else
		ok "commit gate fails on a range git cannot read"
	fi

	commit "$d" "$me" $'ci: check the planted commits\n\nThe parser is generated by byacc.' >/dev/null
	expect_clean "$gate" "commit gate passes a scoped subject and a parser generated by byacc" "$base..HEAD"
	base=$(git -C "$d" rev-parse HEAD)

	# SYSTEM-DESIGN.md 2.7, commit identity: each message below says how the
	# change was produced, and the last identity is a tool's.
	for message in \
		$'ci: fix\n\nCo-authored-by: Someone <x@example.com>' \
		$'ci: fix\n\nGenerated with [Some Tool](https://example.com)' \
		$'ci: fix\n\nWritten with an AI assistant.' \
		$'ci: fix\n\nDrafted by Claude.' \
		$'Fix the thing' \
		"ci: $(printf 'x%.0s' {1..70})"; do
		sha=$(commit "$d" "$me" "$message")
		expect_caught "$gate" "commit gate refuses '${message##*$'\n'}'" "${sha:0:10}" "$base..HEAD"
		git -C "$d" reset -q --hard "$base"
	done
	sha=$(commit "$d" 'Copilot <copilot@users.noreply.github.com' 'ci: fix')
	expect_caught "$gate" "commit gate refuses a tool's identity" "${sha:0:10}" "$base..HEAD"
}

test_crate_licence_gate() {
	local d
	d=$(fresh crates check-crate-licenses.sh)

	# A replay shaped like the real thing: cargo's progress on stderr would be
	# mixed in by a `2>&1` capture, and a crate listed twice carries " (*)".
	listing() {
		cat <<-EOF
			    Updating crates.io index
			proc-macro2 v1.0.101 (*)|MIT OR Apache-2.0
			quote v1.0.40|MIT OR Apache-2.0
			nested v1.0.0|(MIT OR Apache-2.0) AND BSD-3-Clause
			exc v1.0.0|Apache-2.0 WITH LLVM-exception
		EOF
	}
	listing >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >"$work/out" 2>&1; then
		ok "crate licence gate passes progress lines, (*) marks, OR, AND and WITH"
	else
		bad "crate licence gate: rejected an accepted listing"
		cat "$work/out" >&2
	fi

	# GAP-56: a copyleft term refuses the crate whatever the operator, so a
	# dual licence with a GPL branch fails like a GPL-only one. This line used
	# to sit in the passing listing above.
	printf 'serde v1.0.229|MIT OR GPL-2.0\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >"$work/out" 2>&1; then
		bad "crate licence gate: an OR with GPL was accepted"
	elif ! grep -qF 'serde v1.0.229' "$work/out"; then
		bad "crate licence gate: failed but never named the crate"
	else
		ok "crate licence gate catches GPL inside an OR"
	fi

	printf 'gpl v1.0.0|GPL-2.0-only\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >/dev/null 2>&1; then
		bad "crate licence gate: a GPL crate was accepted"
	else
		ok "crate licence gate catches a GPL crate"
	fi

	# A trailing operator leaves a branch that names no licence; it must not be
	# read as an empty id matching the allow list.
	printf 'dangle v1.0.0|MIT AND\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >/dev/null 2>&1; then
		bad "crate licence gate: a dangling AND was accepted"
	else
		ok "crate licence gate rejects a dangling operator"
	fi

	# The same cases as license.rs's unit test, so the two readers agree: an
	# expression must parse to its last token, a legacy copyleft spelling is
	# still copyleft, WITH takes only a listed exception, and case folds in
	# ASCII only (LC_ALL is set here to prove the gate does not inherit it).
	for expr in 'MIT SSPL-1.0' 'MIT or SSPL-1.0' 'MIT OR' '(MIT' 'MIT WITH' \
		'MIT OR GPLv2' 'MIT OR LicenseRef-GPL-2.0' 'MIT OR GNU-GPL-2.0' 'MIT OR GPL_2.0' \
		'MIT WITH SSPL-1.0' 'MİT'; do
		printf 'tail v1.0.0|%s\n' "$expr" >"$work/crates.txt"
		if LC_ALL=C.UTF-8 CRATE_LICENSES_FILE="$work/crates.txt" \
			"$d/Tools/ci/check-crate-licenses.sh" >/dev/null 2>&1; then
			bad "crate licence gate: accepted '$expr'"
		else
			ok "crate licence gate refuses '$expr'"
		fi
	done

	# A family followed or preceded by letters is another id, so these pass on
	# their MIT branch, as they do in license.rs.
	printf 'other v1.0.0|%s\n' 'MIT OR GPLish' 'GPLvanity OR MIT' 'MIT OR xGPL-2.0' \
		'MIT OR GPLGPL-2.0' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >"$work/out" 2>&1; then
		ok "crate licence gate judges GPLish, GPLvanity, xGPL and GPLGPL as other ids"
	else
		bad "crate licence gate: took an id with letters around a family for the family"
		cat "$work/out" >&2
	fi

	# The policy file has one reading: a line rv would skip must not count here.
	cp "$d/Tools/ci/licence-policy.txt" "$work/policy.txt"
	printf '  allow SSPL-1.0\n' >>"$d/Tools/ci/licence-policy.txt"
	printf 'tail v1.0.0|SSPL-1.0\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >/dev/null 2>&1; then
		bad "crate licence gate: read an indented policy line"
	else
		ok "crate licence gate refuses a policy line rv cannot read"
	fi
	cp "$work/policy.txt" "$d/Tools/ci/licence-policy.txt"

	# A CRLF listing leaves `\r` on the licence, which separates tokens on both
	# sides; and called directly, the rule judges every line of an expression.
	printf 'crlf v1.0.0|MIT\r\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >"$work/out" 2>&1; then
		ok "crate licence gate reads a CRLF listing"
	else
		bad "crate licence gate: refused 'MIT' with a carriage return"
		cat "$work/out" >&2
	fi
	if (root=$d && . "$d/Tools/ci/licence-policy.sh" && licence_verdict x $'MIT\nGPL-2.0') 2>/dev/null; then
		bad "licence rule: judged only the first line of 'MIT<newline>GPL-2.0'"
	else
		ok "licence rule judges every line of an expression"
	fi

	# No licence field on a registry crate is the hole ADR-24 closed: it used
	# to be skipped, which let an unjudged dependency through.
	printf 'serde v1.0.229|MIT\nnolic v1.0.0|\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >"$work/out" 2>&1; then
		bad "crate licence gate: a crate with no licence field was accepted"
	elif ! grep -qF 'nolic v1.0.0' "$work/out"; then
		bad "crate licence gate: failed on the empty licence but never named the crate"
	else
		ok "crate licence gate catches a registry crate with no licence"
	fi

	# A path crate is the workspace's own code and carries no licence field;
	# it must not be reported as an unjudged dependency.
	printf 'rv v0.1.0 (/src/Tools/rv)|\nserde v1.0.229|MIT\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >"$work/out" 2>&1; then
		ok "crate licence gate lets a path crate through"
	else
		bad "crate licence gate: a path crate was reported as unlicensed"
		cat "$work/out" >&2
	fi

	# A listing that names no crate proves nothing, and saying OK would be a
	# vacuous pass.
	printf '    Updating crates.io index\n' >"$work/crates.txt"
	if CRATE_LICENSES_FILE="$work/crates.txt" "$d/Tools/ci/check-crate-licenses.sh" >/dev/null 2>&1; then
		bad "crate licence gate: reported OK over an empty listing"
	else
		ok "crate licence gate refuses a listing with no crate"
	fi
}

test_host_tool_matrix() {
	local d tool n missed
	local -a deny
	d=$(fresh matrix check-host-tools.sh)
	# The names SYSTEM-DESIGN.md 2.2 and ADR-17 keep out of the build, kept here
	# apart from the gate's own lists, so a name dropped from the gate fails
	# this test. Commas, not blanks, keep the gate from reading the list as
	# commands.
	IFS=, read -r -a deny <<<'gcc,g++,cc,c++,cpp,bison,yacc,make,gmake,m4,patch,gpatch,objcopy,objdump,readelf,ranlib,nm,ld,ld.bfd,ld.gold,gold,ar,as,strip,size,strings,addr2line,c++filt,elfedit,gprof,gdb,autoconf,automake,libtool,gperf,flex,lex,perl,sed,gsed,awk,gawk,grub-mkrescue,grub2-mkimage,cmake,python,python3,apt-get'
	for tool in "${deny[@]}"; do
		printf '%s --version\n' "$tool"
	done >"$d/Boot/planted.sh"
	commit_all "$d"
	if "$d/Tools/ci/check-host-tools.sh" >"$work/out" 2>&1; then
		bad "host-tool gate: accepted a file that invokes every restricted tool"
		return
	fi
	missed=""
	for n in "${!deny[@]}"; do
		grep -qF -- "Boot/planted.sh:$((n + 1)):" "$work/out" || missed+=" ${deny[n]}"
	done
	if [ -n "$missed" ]; then
		bad "host-tool gate: never named$missed"
	else
		ok "host-tool gate names every restricted tool"
	fi
}

test_vendored_licence_gate() {
	local d gate
	d=$(fresh vlic check-vendored-licenses.sh)
	gate=$d/Tools/ci/check-vendored-licenses.sh
	mkdir -p "$d/Vendored/thing/src" "$d/Vendored/thing/gen"
	cat >"$d/VENDORS" <<-'EOF'
		[[vendor]]
		name     = "thing"
		path     = "Vendored/thing"
		tag      = "v1"
		commit   = "ac9718fb1af618d5ce8678d0dc6e8a58f252216f"
		tree     = "c35cb043fc736ee3b03605433566b0008fb4d067"
		license  = "BSD-2-Clause"
		prune    = ["gen/lexer.c"]
	EOF
	printf 'Apple licence text\n' >"$d/Vendored/thing/APPLE_LICENSE"
	printf '/* SPDX-License-Identifier: BSD-2-Clause */\nint a(void) { return 0; }\n' \
		>"$d/Vendored/thing/src/a.c"
	commit_all "$d"
	if ! "$gate" --write >"$work/out" 2>&1; then
		bad "vendored licence gate: could not write an expectation for a clean tree"
		cat "$work/out" >&2
		return
	fi
	commit_all "$d"
	vlic_clean() {
		if "$gate" >"$work/out" 2>&1; then ok "$1"; else
			bad "$1: clean tree rejected"
			cat "$work/out" >&2
		fi
	}
	vlic_clean "vendored licence gate passes a fingerprinted tree"

	# VENDORS is TOML: a quoted `fetch` is a string, which rv refuses, and a
	# comma inside a quoted prune path is part of the path.
	cp "$d/VENDORS" "$work/vendors"
	printf '\n[[vendor]]\nname     = "fetched"\npath     = "build/vendor/fetched"\nlicense  = "MIT"\nfetch    = "true"\n' \
		>>"$d/VENDORS"
	commit_all "$d"
	expect_caught "$gate" "vendored licence gate refuses a quoted fetch" "fetch is true or false"
	cp "$work/vendors" "$d/VENDORS"
	printf '/* SPDX-License-Identifier: GPL-2.0-only */\n' >"$d/Vendored/thing/gen/x,y.c"
	cp "$d/VENDORS" "$work/vendors"
	while IFS= read -r line; do
		[ "$line" != 'prune    = ["gen/lexer.c"]' ] || line='prune    = ["gen/lexer.c", "gen/x,y.c"]'
		printf '%s\n' "$line"
	done <"$work/vendors" >"$d/VENDORS"
	commit_all "$d"
	vlic_clean "vendored licence gate reads a comma inside a quoted prune path"
	rm -f "$d/Vendored/thing/gen/x,y.c"
	cp "$work/vendors" "$d/VENDORS"
	commit_all "$d"

	# A fetched tree is not in the checkout, but its VENDORS licence is
	# judged all the same, as rv vendors check judges it.
	cp "$d/VENDORS" "$work/vendors"
	printf '\n[[vendor]]\nname     = "fetched"\npath     = "build/vendor/fetched"\nlicense  = "GPL-2.0-only"\nfetch    = true\n' \
		>>"$d/VENDORS"
	commit_all "$d"
	expect_caught "$gate" "vendored licence gate judges a fetched tree's licence" "fetched: VENDORS"
	cp "$work/vendors" "$d/VENDORS"
	commit_all "$d"

	# Copyleft inside a vendored tree is the defect GAP-65 names: no other gate
	# looks there, so the header has to be caught by name.
	printf '/* SPDX-License-Identifier: GPL-2.0-only */\nint b(void) { return 1; }\n' \
		>"$d/Vendored/thing/src/bad.c"
	commit_all "$d"
	expect_caught "$gate" "vendored licence gate catches a GPL header in a vendored tree" \
		Vendored/thing/src/bad.c
	# --write must not launder it into the expectation.
	if "$gate" --write >"$work/out" 2>&1; then
		bad "vendored licence gate: --write blessed a GPL header"
	else
		ok "vendored licence gate refuses to write an expectation holding GPL"
	fi
	rm -f "$d/Vendored/thing/src/bad.c"
	commit_all "$d"

	# The header is read to the end of the line and the tag in any case, as rv
	# reads it; a narrower reader recorded these as MIT or never saw the file.
	local hdr
	for hdr in 'SPDX-License-Identifier: MIT, GPL-2.0-only' \
		'SPDX-License-Identifier: MIT/GPL-2.0' \
		'spdx-license-identifier: GPL-2.0-only'; do
		printf '/* %s */\nint c(void) { return 2; }\n' "$hdr" >"$d/Vendored/thing/src/odd.c"
		commit_all "$d"
		# A new file fails the fingerprint whatever it says, so the copyleft
		# verdict is what has to show.
		expect_caught "$gate" "vendored licence gate reads '$hdr'" "is prohibited"
		rm -f "$d/Vendored/thing/src/odd.c"
		commit_all "$d"
	done

	# A rewritten licence text keeps its id but changes what was agreed to.
	printf 'Apple licence text, silently relicensed\n' >"$d/Vendored/thing/APPLE_LICENSE"
	commit_all "$d"
	expect_caught "$gate" "vendored licence gate catches a rewritten licence text" \
		Vendored/thing/APPLE_LICENSE
	printf 'Apple licence text\n' >"$d/Vendored/thing/APPLE_LICENSE"
	commit_all "$d"

	# A pruned path is generator output that is deliberately absent, so a copy
	# left behind must not be reported as a new licence source.
	printf '/* SPDX-License-Identifier: BSD-2-Clause */\nint l(void) { return 0; }\n' \
		>"$d/Vendored/thing/gen/lexer.c"
	commit_all "$d"
	vlic_clean "vendored licence gate ignores a pruned path"

	# Comment markers are dropped from both ends until none is left, so an HTML
	# header and a doubled closer read as the licence they name.
	printf '<!-- SPDX-License-Identifier: BSD-2-Clause -->-->\n' >"$d/Vendored/thing/src/b.html"
	printf '/* SPDX-License-Identifier: BSD-2-Clause */*/\nint e(void);\n' >"$d/Vendored/thing/src/e.c"
	commit_all "$d"
	if "$gate" --write >"$work/out" 2>&1; then
		ok "vendored licence gate reads headers behind comment closers"
	else
		bad "vendored licence gate: refused a BSD-2-Clause header behind closers"
		cat "$work/out" >&2
	fi
}

test_host_tool_gate
test_host_tool_forms
test_host_tool_matrix
test_spdx_gate
test_format_gate
test_crate_licence_gate
test_vendored_licence_gate
test_commit_gate

echo "planted gate tests: $passed passed, $failed failed, $notice notice"
[[ $failed -eq 0 ]]
