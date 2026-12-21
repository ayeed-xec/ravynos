<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# APFS corpus fixtures

Real APFS images made by macOS 26.5, one per row of the corpus table in
`Docs/design/apfs/test-plan.md`. Each image is checked in beside its manifest:

```
plain.raw.gz            the raw image, gzip -9 (plain.raw uncompressed)
plain.raw.manifest.json what a reader must find in it (schema apfs-corpus-manifest/1)
plain.fsck.txt          fsck_apfs -n output and exit status from the Mac
```

## How the images are made

Only the owner runs the maker, on a Mac with macOS 26.5 (it needs raw disk
access). It uses `hdiutil` and `diskutil` only and refuses to overwrite any
existing file:

```
Tools/apfs/make-corpus.sh -o .scratch/apfs-corpus/2026-12-21
```

This writes `.raw`, `.raw.gz`, `.raw.manifest.json` and `.fsck.txt` for each
case. Copy the `.raw.gz`, `.raw.manifest.json` and `.fsck.txt` files here and
commit them; do not copy the uncompressed `.raw`, and do not hand-edit a
manifest. Check a case again by naming it:

```
Tools/apfs/make-corpus.sh -o .scratch/apfs-corpus/2026-12-21-xattrs xattrs
```

The script marks `hdiutil`/`diskutil` flags it could not confirm from a manual
page as UNVERIFIED in its comments; confirm those on 26.5 and drop the mark
once a run succeeds.

No image or manifest is invented here: until the owner has run the maker on
26.5 this directory holds only this README, and `Tests/host/apfs_read/run.sh`
prints `apfs_read: SKIP: no corpus fixtures` and exits 77 (not a pass).

Cases `encrypted` and `snapshots` are not produced by the script yet.
