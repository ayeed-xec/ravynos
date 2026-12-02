// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#ifndef RV_LOADER_DTREE_H
#define RV_LOADER_DTREE_H

#include <stdint.h>

/*
 * A small builder for XNU's flattened device tree.
 *
 * Every node gets a "name" property automatically: XNU finds children by
 * comparing that property (Kernel/xnu/pexpert/gen/device_tree.c:215-228) and
 * skipProperties() reports "no children" for a node with zero properties
 * (Kernel/xnu/pexpert/gen/device_tree.c:138-139), so a node without at least
 * one property is unreachable.
 */

#define RV_DT_MAX_NODES 16
#define RV_DT_MAX_PROPS 40
#define RV_DT_VALUE_POOL 512
#define RV_DT_PROP_NAME_LENGTH 32
#define RV_DT_NODE_NAME_LENGTH 64

struct rv_dt_prop {
    const char *name;
    uint32_t length;
    uint16_t node;
    uint16_t value_offset;
};

struct rv_dt_node {
    const char *name;
    int16_t parent;
    uint16_t child_count;
    uint16_t prop_count;
    uint16_t props[RV_DT_MAX_PROPS];
    uint16_t children[RV_DT_MAX_NODES];
};

struct rv_dt {
    struct rv_dt_node nodes[RV_DT_MAX_NODES];
    struct rv_dt_prop props[RV_DT_MAX_PROPS];
    uint8_t values[RV_DT_VALUE_POOL];
    uint16_t node_count;
    uint16_t prop_count;
    uint16_t value_used;
    int error;
};

void rv_dt_init(struct rv_dt *dt);

/* Root is node 0 and must be added before any other node. Returns its index or -1. */
int rv_dt_root(struct rv_dt *dt, const char *name);

/* Adds a child of an existing node. Returns the new node's index or -1. */
int rv_dt_node(struct rv_dt *dt, int parent, const char *name);

/* Adds a property whose value is copied into the builder. Returns 0 or -1. */
int rv_dt_prop(struct rv_dt *dt, int node, const char *name, const void *value, uint32_t length);

/* String values include the terminating NUL, as XNU's strings do. */
int rv_dt_string(struct rv_dt *dt, int node, const char *name, const char *value);
int rv_dt_u32(struct rv_dt *dt, int node, const char *name, uint32_t value);
int rv_dt_u64(struct rv_dt *dt, int node, const char *name, uint64_t value);

/* Size of the flattened blob, or 0 if the tree is invalid. */
uint32_t rv_dt_size(const struct rv_dt *dt);

/*
 * Flattens the tree into buf, which must be 4-byte aligned because XNU aligns
 * property values with an absolute-address mask
 * (Kernel/xnu/pexpert/gen/device_tree.c:119-120). Returns the number of bytes
 * written, or 0 if the tree is invalid or does not fit.
 */
uint32_t rv_dt_build(const struct rv_dt *dt, void *buf, uint32_t capacity);

#endif
