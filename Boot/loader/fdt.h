// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#ifndef RV_LOADER_FDT_H
#define RV_LOADER_FDT_H

#include <stdint.h>

/*
 * A read-only flattened device tree (Devicetree Specification v0.4, chapter
 * 5), as the firmware publishes it in the UEFI configuration table. Every
 * walk is bounded by the blob's own sizes; a malformed blob is refused, never
 * followed. Nodes are named by their offset into the structure block.
 */

#define RV_FDT_MAGIC 0xd00dfeedu
#define RV_FDT_ERR -1

struct rv_fdt {
    const uint8_t *blob;
    uint32_t size;
    uint32_t off_struct;
    uint32_t size_struct;
    uint32_t off_strings;
    uint32_t size_strings;
};

// 0 when blob holds a version >= 17 tree inside [blob, blob + limit).
int rv_fdt_open(struct rv_fdt *fdt, const void *blob, uint64_t limit);

// The node at path ("/", "/cpus", "/cpus/cpu@0"), matched on whole names or on
// the part before '@'; RV_FDT_ERR when absent.
int rv_fdt_path(const struct rv_fdt *fdt, const char *path);

// The first node after `after` (-1: from the start) whose "compatible" list
// contains `compatible`.
int rv_fdt_compatible(const struct rv_fdt *fdt, int after, const char *compatible);

// The first child of `node` whose name starts with `prefix`.
int rv_fdt_child(const struct rv_fdt *fdt, int node, const char *prefix);

// How many children of `node` have a name that starts with `prefix`.
uint32_t rv_fdt_child_count(const struct rv_fdt *fdt, int node, const char *prefix);

// A property of `node`: its value and length, or 0.
const uint8_t *rv_fdt_prop(const struct rv_fdt *fdt, int node, const char *name, uint32_t *length);

// The parent of `node`, or RV_FDT_ERR for the root.
int rv_fdt_parent(const struct rv_fdt *fdt, int node);

// The cell counts that apply to `node`'s reg (its parent's #address-cells and
// #size-cells; the defaults 2 and 1 when the parent has none).
void rv_fdt_cells(const struct rv_fdt *fdt, int node, uint32_t *address_cells,
                  uint32_t *size_cells);

// Entry `index` of `node`'s reg; 0 on success.
int rv_fdt_reg(const struct rv_fdt *fdt, int node, uint32_t index, uint64_t *base, uint64_t *size);

// A big-endian 32-bit cell.
uint32_t rv_fdt_be32(const uint8_t *p);

#endif
