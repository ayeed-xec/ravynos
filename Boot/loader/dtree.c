// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "dtree.h"
#include "util.h"

#include <stddef.h>

#define RV_DT_NODE_HEADER_SIZE 8u
#define RV_DT_PROP_HEADER_SIZE 36u

static int rv_dt_fail(struct rv_dt *dt)
{
    dt->error = 1;
    return -1;
}

static int rv_dt_name_length(const char *name, uint32_t limit)
{
    uint32_t length = 0;
    if (name == NULL)
        return -1;
    while (length < limit && name[length] != '\0')
        length++;
    if (length == limit)
        return -1;
    return (int)length;
}

static uint32_t rv_dt_align4(uint32_t value)
{
    return (value + 3u) & ~3u;
}

void rv_dt_init(struct rv_dt *dt)
{
    rv_memset(dt, 0, sizeof(*dt));
    dt->error = 0;
}

int rv_dt_root(struct rv_dt *dt, const char *name)
{
    if (dt->error || dt->node_count != 0)
        return rv_dt_fail(dt);
    return rv_dt_node(dt, -1, name);
}

int rv_dt_node(struct rv_dt *dt, int parent, const char *name)
{
    if (dt->error)
        return -1;
    if (rv_dt_name_length(name, RV_DT_NODE_NAME_LENGTH) < 0)
        return rv_dt_fail(dt);
    if (dt->node_count >= RV_DT_MAX_NODES)
        return rv_dt_fail(dt);
    if (parent < -1 || parent >= (int)dt->node_count)
        return rv_dt_fail(dt);
    if (parent == -1 && dt->node_count != 0)
        return rv_dt_fail(dt);

    uint16_t index = dt->node_count;
    struct rv_dt_node *node = &dt->nodes[index];
    rv_memset(node, 0, sizeof(*node));
    node->name = name;
    node->parent = (int16_t)parent;
    dt->node_count++;

    if (parent >= 0) {
        struct rv_dt_node *owner = &dt->nodes[parent];
        if (owner->child_count >= RV_DT_MAX_NODES)
            return rv_dt_fail(dt);
        owner->children[owner->child_count++] = index;
    }
    // XNU reaches a child by its "name" property, not by any header field
    // (Kernel/xnu/pexpert/wide/device_tree.c, DTGetChildEntry), so every node
    // carries its own name as its first property.
    if (rv_dt_string(dt, index, "name", name) != 0)
        return -1;
    return index;
}

int rv_dt_prop(struct rv_dt *dt, int node, const char *name, const void *value, uint32_t length)
{
    int name_length;
    struct rv_dt_prop *prop;
    struct rv_dt_node *owner;

    if (dt->error)
        return -1;
    name_length = rv_dt_name_length(name, RV_DT_PROP_NAME_LENGTH);
    if (name_length < 0)
        return rv_dt_fail(dt);
    if (node < 0 || node >= (int)dt->node_count)
        return rv_dt_fail(dt);
    if (dt->prop_count >= RV_DT_MAX_PROPS)
        return rv_dt_fail(dt);
    if (length > 0 && value == NULL)
        return rv_dt_fail(dt);
    if ((uint32_t)dt->value_used + length > RV_DT_VALUE_POOL)
        return rv_dt_fail(dt);

    owner = &dt->nodes[node];
    if (owner->prop_count >= RV_DT_MAX_PROPS)
        return rv_dt_fail(dt);
    prop = &dt->props[dt->prop_count];
    prop->name = name;
    prop->length = length;
    prop->node = (uint16_t)node;
    prop->value_offset = dt->value_used;
    if (length > 0)
        rv_memcpy(dt->values + dt->value_used, value, length);
    dt->value_used = (uint16_t)(dt->value_used + length);
    owner->props[owner->prop_count++] = dt->prop_count;
    dt->prop_count++;
    return 0;
}

int rv_dt_string(struct rv_dt *dt, int node, const char *name, const char *value)
{
    int length = rv_dt_name_length(value, 0x7fffffffu);
    if (length < 0)
        return rv_dt_fail(dt);
    return rv_dt_prop(dt, node, name, value, (uint32_t)length + 1u);
}

int rv_dt_u32(struct rv_dt *dt, int node, const char *name, uint32_t value)
{
    uint8_t cells[4];
    cells[0] = (uint8_t)value;
    cells[1] = (uint8_t)(value >> 8);
    cells[2] = (uint8_t)(value >> 16);
    cells[3] = (uint8_t)(value >> 24);
    return rv_dt_prop(dt, node, name, cells, sizeof(cells));
}

int rv_dt_u64(struct rv_dt *dt, int node, const char *name, uint64_t value)
{
    uint8_t cells[8];
    for (uint32_t i = 0; i < sizeof(cells); i++)
        cells[i] = (uint8_t)(value >> (8u * i));
    return rv_dt_prop(dt, node, name, cells, sizeof(cells));
}

static uint32_t rv_dt_node_size(const struct rv_dt *dt, int index)
{
    const struct rv_dt_node *node = &dt->nodes[index];
    uint32_t size = RV_DT_NODE_HEADER_SIZE;

    for (uint32_t i = 0; i < node->prop_count; i++)
        size += RV_DT_PROP_HEADER_SIZE + rv_dt_align4(dt->props[node->props[i]].length);
    for (uint32_t i = 0; i < node->child_count; i++)
        size += rv_dt_node_size(dt, node->children[i]);
    return size;
}

uint32_t rv_dt_size(const struct rv_dt *dt)
{
    if (dt->error || dt->node_count == 0)
        return 0;
    return rv_dt_node_size(dt, 0);
}

static void rv_dt_put_u32(uint8_t *place, uint32_t value)
{
    place[0] = (uint8_t)value;
    place[1] = (uint8_t)(value >> 8);
    place[2] = (uint8_t)(value >> 16);
    place[3] = (uint8_t)(value >> 24);
}

static void rv_dt_emit_node(const struct rv_dt *dt, int index, uint8_t *buf, uint32_t *position)
{
    const struct rv_dt_node *node = &dt->nodes[index];
    uint32_t at = *position;

    rv_dt_put_u32(buf + at, node->prop_count);
    rv_dt_put_u32(buf + at + 4, node->child_count);
    at += RV_DT_NODE_HEADER_SIZE;

    for (uint32_t i = 0; i < node->prop_count; i++) {
        const struct rv_dt_prop *prop = &dt->props[node->props[i]];
        uint32_t name_length = (uint32_t)rv_dt_name_length(prop->name, RV_DT_PROP_NAME_LENGTH);
        rv_memset(buf + at, 0, RV_DT_PROP_NAME_LENGTH);
        rv_memcpy(buf + at, prop->name, name_length);
        rv_dt_put_u32(buf + at + 32, prop->length);
        if (prop->length > 0)
            rv_memcpy(buf + at + RV_DT_PROP_HEADER_SIZE, dt->values + prop->value_offset,
                      prop->length);
        at += RV_DT_PROP_HEADER_SIZE + rv_dt_align4(prop->length);
    }
    for (uint32_t i = 0; i < node->child_count; i++)
        rv_dt_emit_node(dt, node->children[i], buf, &at);
    *position = at;
}

uint32_t rv_dt_build(const struct rv_dt *dt, void *buf, uint32_t capacity)
{
    uint8_t *out = buf;
    uint32_t size = rv_dt_size(dt);
    uint32_t position = 0;

    if (size == 0 || out == NULL)
        return 0;
    if (((uintptr_t)out & 3u) != 0 || capacity < size)
        return 0;
    rv_dt_emit_node(dt, 0, out, &position);
    if (position != size)
        return 0;
    return position;
}
