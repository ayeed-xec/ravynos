# libapfs vs macOS APFS read benchmark

Machine: Apple M3 Pro, macOS 26.3. Corpus: `Tests/fixtures/apfs/*.raw.gz`.

## How it was run

```
APFS_BENCH_MACOS=1 RV_BUILD_DIR=.scratch/apfs_bench/r4 bash Tests/host/apfs_bench/run.sh 5
exit=0
```

- `bench.c` is built with `clang -O2` together with every `Kernel/libapfs/src/*.c`.
- libapfs reads the decompressed `.raw` through `pread(2)`, one call per `read_blocks`.
- **cold**: fresh `apfs_nx_open` and `apfs_volume_open`, then every regular file read in
  1 MiB `apfs_volume_read` calls. Five repetitions.
- **warm**: the same read again on the same open volume. Five repetitions.
- **rand4k**: 500 reads of 4 KiB at random offsets in the largest file, five repetitions
  (2500 calls in all).
- **macOS**: a copy of each `.raw`, hard-linked as `.cdr`, attached with
  `hdiutil attach -readonly -noverify -nobrowse`. Files are read with `read(2)` (1 MiB) and
  `pread(2)` (4 KiB). Cold is one pass after a fresh attach, repeated over five attaches.
  Warm is five passes on the last attach. Every device was detached by name;
  `hdiutil info` showed none left.
- No `sudo purge`. Both sides read an image file that is in the host page cache, so
  **"cold" means a cold filesystem, not a cold disk**. The macOS numbers are page-cache
  affected, and the libapfs numbers are too.

The script prints one TSV line per fixture, side and kind. This run's output stays in `.scratch/apfs_bench/r4.tsv` and is not committed.

## Results

MB/s comes from the median whole-pass time; latency is per call. "Bytes" is the total
file data read per pass. Most fixtures hold under 1 KiB of data, so their MB/s mostly
measures fixed per-file cost.

| fixture | bytes | libapfs cold MB/s | macOS cold MB/s | libapfs warm MB/s | macOS warm MB/s | libapfs 4K med/p95 µs | macOS 4K med/p95 µs |
|---|---:|---:|---:|---:|---:|---:|---:|
| aged | 131522 | 198.5 | 165.1 | 259.6 | 525.2 | 22.25 / 35.54 | 0.83 / 1.25 |
| casesens | 218 | 2.2 | 0.6 | 6.8 | 3.2 | 5.79 / 6.58 | 0.50 / 0.58 |
| clones | 786672 | 3189.7 | 1672.7 | 4637.7 | 6676.2 | 7.04 / 7.79 | 0.50 / 0.96 |
| compressed | 1172406 | 1170.4 | 1084.3 | 1289.5 | 7176.2 | 18.21 / 22.58 | 0.50 / 0.71 |
| full | 262 | 2.5 | 0.6 | 8.1 | 3.9 | 6.25 / 6.46 | 0.42 / 0.50 |
| hardlinks | 292 | 2.7 | 1.0 | 7.5 | 2.4 | 6.17 / 6.46 | 0.42 / 0.62 |
| normalization | 271 | 2.5 | 0.8 | 6.2 | 3.2 | 6.21 / 6.62 | 0.42 / 0.46 |
| plain | 131440 | 488.1 | 230.0 | 658.8 | 679.9 | 18.00 / 19.58 | 0.50 / 0.75 |
| roles | 131440 | 444.7 | 211.2 | 664.7 | 393.5 | 18.50 / 21.88 | 0.54 / 0.96 |
| sparse | 4194505 | 30131.0 | 4813.0 | 58022.5 | 9524.8 | 6.00 / 6.92 | 1.04 / 2.29 |
| xattrs | 208 | 2.7 | 0.8 | 11.2 | 2.5 | 6.38 / 7.92 | 0.46 / 0.67 |

The libapfs fresh open (`apfs_nx_open` + `apfs_volume_open`) takes a median of 60–90 µs.

### Reading the table

- **Cold, whole files:** libapfs is ahead on every fixture, by 1.1× to 6×. macOS cold
  pays for vnode creation, the first touch through the disk-image driver and the
  unified buffer cache fill. libapfs pays only for `pread` on an already cached host file.
  This is not like for like, and it does not show libapfs is faster on a real disk.
- **Warm, whole files:** macOS serves from the UBC and wins wherever there is real data:
  compressed (7176 vs 1290 MB/s, 5.6×), aged (2×) and clones (1.4×). libapfs has no
  cache, so warm costs the same as cold apart from the open. libapfs only leads on the
  tiny fixtures and on sparse: macOS reads the 4 MiB of holes as zero pages, while
  libapfs `memset`s them without touching the disk.
- **Random 4 KiB:** macOS takes 0.4–1.0 µs a call. libapfs takes 6–7 µs on small or
  sparse files and **18–22 µs** on 128–256 KiB files, plain and compressed alike.
  That is 20× to 40× slower.

Answer to "is libapfs faster than macOS?": **no, for any repeated or random read.** It
only looks faster on first-pass reads of a page-cached image, which is not a
fair setup.

## Profile

```
./bench lib plain plain.raw 3000 & sample $! 4 -file sample-plain.txt            # sample exit=0, bench exit=0
./bench lib compressed compressed.raw 3000 & sample $! 4 -file sample-compressed.txt  # sample exit=0, bench exit=0
```

Top of stack, 1 ms samples over 4 s (≈3400 samples each):

| leaf | plain | compressed |
|---|---:|---:|
| `apfs_fletcher64` (via `apfs_obj_verify`) | 2588 (≈76%) | 1633 (≈48%) |
| `pread` (block reads) | 715 (≈21%) | 666 (≈20%) |
| `apfs_lzvn_decode` | n/a | 951 (≈28%) |
| `apfs_btree_find_le` / `node_entry` / `apfs_omap_lookup` self time | ≈45 (≈1%) | ≈30 (≈1%) |

Callers: the checksum time comes almost entirely from `apfs_btree_find_le` and
`apfs_omap_lookup`. Every lookup re-reads every B-tree node from the root (omap tree and
fs tree) and re-verifies each node's Fletcher-64 checksum. Key comparison and search
inside nodes cost almost nothing. A 4 KiB read of a 128 KiB file is about 4 node fetches.
Each fetch is one `pread` plus one 4 KiB checksum, which is where the 18 µs goes.

## Optimisations, ranked by measured cost

1. **Cache verified B-tree nodes (omap and fs tree) by physical address and xid.**
   Re-reading and re-checksumming nodes takes about 97% of plain-file time
   (fletcher64 76% + pread 21%) and about 68% for compressed files. Verifying a node once
   per mount removes the checksum cost on every later lookup. Keeping the node also
   removes the `pread`. This should bring random 4 KiB reads close to the cost of the data
   block read alone.
2. **Cache decoded decmpfs chunks**, at least the last chunk per inode. In the
   compressed profile, 28% of samples are in `apfs_lzvn_decode`, because every 4 KiB read
   decodes its whole 64 KiB chunk again. A one-chunk cache makes sequential and nearby
   reads decode each chunk once.
3. **Faster Fletcher-64**, with wider accumulators, fewer modulo steps and no
   per-word byte swap on little-endian hosts. This is still worth doing after (1), because
   cold opens and cache misses verify every node.

## Not verified

- Not verified: cold-disk numbers on either side. No `sudo purge` was run, and the images
  were in the host page cache.
- Not verified: LZFSE and zlib decoder cost. The profile only exercised the files
  `compressed` holds, and its hot decoder was LZVN.
- Not verified: the full-tree-walk fallback for gaps between extents. It did not show up
  in either profile.
- Not verified: behaviour on large files. The largest file in the corpus is 4 MiB
  (sparse), and the largest with real data is 256 KiB.
- Not verified: macOS `roles` reads volume index 0 only (the first mounted volume),
  matching libapfs `fs_oid[0]`. The other volumes were attached but not read.
