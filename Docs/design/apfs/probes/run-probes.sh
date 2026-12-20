#!/bin/zsh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
# Black-box APFS probes. Creates its own raw disk images, attaches them, uses only
# documented commands, detaches, then parses image bytes with apfsprobe.py.
# Usage: run-probes.sh [--root] [outdir]
#   default        user-level probes -> $OUT (default ./out)
#   --root         root-only probes (fs_snapshot_create(2) on an own image); run as:
#                  sudo zsh run-probes.sh --root /absolute/outdir   (world-readable results)
set -u
export LC_ALL=en_US.UTF-8
HERE=${0:A:h}
ROOT=0
[[ ${1:-} == --root ]] && { ROOT=1; shift; }
if (( ROOT )); then OUT=${1:-$HERE/root-out}; else OUT=${1:-$HERE/out}; fi
mkdir -p $OUT/mnt && chmod 755 $OUT
cd $OUT
LOG=$OUT/log.txt
sw_vers >> $LOG
typeset -a ATTACHED

log() { print -r -- "$*" | tee -a $LOG; }

mk() {
	local name=$1 size=$2 fs=$3 dev
	mkfile -n $size $OUT/$name.img || { log "mkfile $name failed"; return 1; }
	dev=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -nomount $OUT/$name.img 2>>$LOG | head -n 1 | cut -f 1 | tr -d ' ')
	own_dev $dev $OUT/$name.img || { log "REFUSING newfs on $dev"; [[ -n $dev ]] && hdiutil detach $dev >/dev/null 2>&1; return 1; }
	local opt=()
	[[ $fs == Case-sensitive* ]] && opt=(-e)
	newfs_apfs $opt -v $name $dev >> $LOG 2>&1 || log "newfs_apfs $name failed"
	hdiutil detach $dev >> $LOG 2>&1
}

own_dev() {
	local dev=$1 img=$2
	local line p= f
	while IFS= read -r line; do
		case $line in
		image-path*) p=${line#image-path*: } ;;
		*) f=${line%%[[:space:]]*}; [ "$f" = "$dev" ] && [ "$p" = "$img" ] && return 0 ;;
		esac
	done < <(hdiutil info)
	return 1
}

att() {
	local img=$OUT/$1.img plist dev try
	shift
	for try in 1 2 3; do
		plist=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -plist -owners on -mountrandom $OUT/mnt "$@" $img 2>>$LOG) && break
		sleep 2
	done
	[[ -n $plist ]] || { log "attach $img failed"; return 1; }
	read dev CDEV MNT <<< "$(print -r -- $plist | python3 -I -c '
import plistlib,sys
e=plistlib.loads(sys.stdin.buffer.read())["system-entities"]
c=[x["dev-entry"] for x in e if x.get("content-hint","").startswith("EF57347C")]
m=[x["mount-point"] for x in e if "mount-point" in x]
print(e[0]["dev-entry"], (c or ["-"])[0], (m or ["-"])[0])')"
	own_dev $dev $img || { log "REFUSING: $dev not ours"; hdiutil detach $dev >/dev/null 2>&1; return 1; }
	ATTACHED+=$dev
	DEV=$dev
}

det() { hdiutil detach $1 >> $LOG 2>&1 || hdiutil detach -force $1 >> $LOG 2>&1; ATTACHED=(${ATTACHED:#$1}); }
cleanup() { for d in $ATTACHED; do hdiutil detach -force $d >/dev/null 2>&1; done }
trap cleanup EXIT INT TERM

parse() { python3 -I $HERE/apfsprobe.py $OUT/$1.img > $OUT/$1.json 2>&1; }
snap() { cp -c $OUT/$1.img $OUT/$1.$2.img; parse $1.$2; }

populate() {
	local m=$1
	cd $m
	for n in plain Readme README 'Ä' 'ä' $'A\u0308' 'ß' 'SS' 'Σ' 'σ' 'ς' 'İ' 'i' 'I' 'ı' 'é_nfc' $'e\u0301_nfd'; do print x > "d_$n" 2>>$LOG || log "create d_$n refused (collision)"; done
	print hello > xa
	for s in 16 3803 3804 3805 4096 65536; do xattr -wx user.s$s $(head -c $s /dev/zero | xxd -p | tr -d '\n') xa 2>>$LOG || log "xattr $s failed"; done
	head -c 1048576 /dev/urandom > big
	cp -c big big.clone
	print one > solo
	print link > h1
	ln h1 h2; ln h1 h3
	mkfile -n 8m sparse
	print -n tail | dd of=sparse bs=1 seek=4194304 conv=notrunc 2>/dev/null
	head -c 5000 /dev/zero | tr '\0' a > csmall
	head -c 3000000 /dev/zero | tr '\0' b > clarge
	ditto --hfsCompression csmall csmall.z
	ditto --hfsCompression clarge clarge.z
	ln -s plain sym
	mkdir dir1
	cd - >/dev/null
}

if (( ROOT )); then
	[[ $EUID == 0 ]] || { log "--root needs root"; exit 1; }
	cc -o $OUT/snap $HERE/snap.c >> $LOG 2>&1 || { log "cc snap.c failed"; exit 1; }
	# tmutil localsnapshot takes no target and would snapshot the host's own volumes, so it is not used.
	mk rsnap 1g APFS && att rsnap && {
		print data > $MNT/f1
		sync
		$OUT/snap $MNT probesnap1 >> $LOG 2>&1
		print more > $MNT/f2
		sync
		$OUT/snap $MNT probesnap2 >> $LOG 2>&1
		diskutil apfs listSnapshots $MNT >> $LOG 2>&1
		cd $OUT
		det $DEV
		parse rsnap
	}
	chmod -R a+rX $OUT
	exit 0
fi

for s in 64m 1g 10g; do mk sz$s $s APFS && parse sz$s; done
newfs_apfs -h >> $LOG 2>&1

mk ci 256m APFS && mk cs 256m 'Case-sensitive APFS' && for v in ci cs; do
	snap $v fresh
	att $v && { det $DEV; snap $v mount1; }
	att $v && { populate $MNT; sync; snap $v live; det $DEV; parse $v; }
done

mk xid 64m APFS && {
	parse xid
	for i in 1 2 3; do att xid && { print $i > $MNT/f$i; sync; det $DEV; snap xid m$i; }; done
}

mk roles 10g APFS && att roles -nomount && {
	for r in S D B R V T E; do
		diskutil apfs addVolume $CDEV APFS role$r -role $r -nomount >> $LOG 2>&1 || log "addVolume role $r failed (may need root)"
	done
	det $DEV; parse roles
}

mk fsck 64m APFS && att fsck && { print a > $MNT/a; det $DEV; } && {
	for variant in clean nxsb_latest omap_node fsroot; do
		cp fsck.img fk_$variant.img
		python3 -I $HERE/apfsprobe.py --corrupt $variant $OUT/fk_$variant.img >> $LOG 2>&1
		att fk_$variant -nomount -readonly && {
			fsck_apfs -n /dev/r${DEV#/dev/} > fsck_$variant.txt 2>&1; print "exit=$?" >> fsck_$variant.txt
			det $DEV
		}
		att fk_$variant -readonly && { print "mounted at $MNT" >> fsck_$variant.txt; ls $MNT >> fsck_$variant.txt 2>&1; det $DEV; } || print "mount failed" >> fsck_$variant.txt
		parse fk_$variant
	done
}

mk extra 256m APFS && att extra && {
	cd $MNT
	print hello > xa
	for n in 100 1000 2000 3000 3500 3600 3700 3750 3790 3800 3801 3802; do
		xattr -wx user.s$n $(head -c $n /dev/zero | xxd -p | tr -d '\n') xa 2>>$LOG || log "xattr $n failed"
	done
	for n in 100 1000 3000 4000 8000 20000 70000 200000; do
		head -c $n /dev/zero | tr '\0' q > c$n
		ditto --hfsCompression c$n c$n.z
		ls -lO c$n.z >> $LOG
	done
	head -c 300000 /dev/urandom > crand
	ditto --hfsCompression crand crand.z
	print link > p1; ln p1 p2; ln p1 p3
	sync; cd - >/dev/null
	snap extra before_unlink
	rm $MNT/p1
	sync
	cd $OUT
	det $DEV; parse extra
}

log "done; results in $OUT"
