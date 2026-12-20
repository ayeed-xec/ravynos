/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include <apfs/apfs.h>
#include <apfs/fs.h>
#include <apfs/hash.h>

struct walk_ctx {
    struct apfs_volume *vol;
    int (*cb)(const struct apfs_volume_entry *e, void *arg);
    void *arg;
};

static int fs_walk_leaf(const struct apfs_btree_entry *e, void *arg)
{
    struct walk_ctx *ctx = arg;
    struct apfs_volume_entry ve;
    uint64_t hdr;

    if (e->key_len < 8 || e->val_len == 0)
        return APFS_ERR_CORRUPT;
    hdr = apfs_le64(e->key);
    ve.obj_id = apfs_jkey_id(hdr);
    ve.type = (uint32_t)apfs_jkey_type(hdr);
    ve.key = e->key;
    ve.key_len = e->key_len;
    ve.val = e->val;
    ve.val_len = e->val_len;
    return ctx->cb(&ve, ctx->arg);
}

int apfs_volume_open(struct apfs_host *host, const struct apfs_nx *nx, uint64_t fs_oid,
                     struct apfs_volume *vol)
{
    uint8_t *buf;
    uint32_t type;
    uint32_t tree_type;
    uint64_t omap_oid;
    uint64_t root_tree_oid;
    struct apfs_omap_val val;
    struct apfs_omap comap;
    uint64_t root_paddr;
    int err;
    int rc;

    if (vol == NULL || nx == NULL)
        return APFS_ERR_INVAL;
    rc = apfs_host_check(host, 1);
    if (rc != APFS_ERR_OK)
        return rc;
    if (nx->block_size < 4096 || nx->block_size > 65536 || nx->block_count == 0 || fs_oid == 0 ||
        nx->xid == 0 || nx->omap_oid == 0 || nx->omap_oid >= nx->block_count)
        return APFS_ERR_INVAL;
    err = apfs_omap_open(host, nx->block_size, nx->omap_oid, &comap);
    if (err != APFS_ERR_OK)
        return err;
    err = apfs_omap_lookup(&comap, fs_oid, nx->xid, &val);
    if (err != APFS_ERR_OK)
        return err;
    if (val.ov_size != nx->block_size)
        return APFS_ERR_UNSUPPORTED;
    if (val.ov_paddr == 0 || val.ov_paddr >= nx->block_count)
        return APFS_ERR_BOUNDS;
    buf = host->alloc(nx->block_size);
    if (buf == NULL)
        return APFS_ERR_NOMEM;
    rc = host->read_blocks(host->dev, val.ov_paddr, 1, buf);
    if (rc != 0) {
        host->free(buf, nx->block_size);
        return APFS_ERR_IO;
    }
    err = apfs_obj_verify(buf, nx->block_size);
    if (err != APFS_ERR_OK) {
        host->free(buf, nx->block_size);
        return err;
    }
    type = apfs_le32(buf + 24);
    if ((type & APFS_OBJ_TYPE_MASK) != APFS_TYPE_FS ||
        (type & APFS_OBJ_STORAGETYPE_MASK) != APFS_OBJ_VIRTUAL || (type & APFS_OBJ_NOHEADER) ||
        apfs_le64(buf + 8) != fs_oid) {
        host->free(buf, nx->block_size);
        return APFS_ERR_TYPE;
    }
    if (apfs_le32(buf + offsetof(struct apfs_apfs_superblock, apfs_magic)) != APFS_FS_MAGIC_DISK) {
        host->free(buf, nx->block_size);
        return APFS_ERR_MAGIC;
    }
    tree_type = apfs_le32(buf + offsetof(struct apfs_apfs_superblock, apfs_root_tree_type));
    omap_oid = apfs_le64(buf + offsetof(struct apfs_apfs_superblock, apfs_omap_oid));
    root_tree_oid = apfs_le64(buf + offsetof(struct apfs_apfs_superblock, apfs_root_tree_oid));
    vol->incompat_flags = (uint32_t)apfs_le64(
        buf + offsetof(struct apfs_apfs_superblock, apfs_incompatible_features));
    host->free(buf, nx->block_size);
    if (omap_oid == 0 || omap_oid >= nx->block_count || root_tree_oid == 0)
        return APFS_ERR_CORRUPT;
    if ((tree_type & APFS_OBJ_TYPE_MASK) != APFS_TYPE_BTREE || (tree_type & APFS_OBJ_NOHEADER))
        return APFS_ERR_UNSUPPORTED;
    err = apfs_omap_open(host, nx->block_size, omap_oid, &vol->omap);
    if (err != APFS_ERR_OK)
        return err;
    if ((tree_type & APFS_OBJ_STORAGETYPE_MASK) == APFS_OBJ_VIRTUAL) {
        err = apfs_omap_lookup(&vol->omap, root_tree_oid, nx->xid, &val);
        if (err != APFS_ERR_OK)
            return err;
        if (val.ov_size != nx->block_size)
            return APFS_ERR_UNSUPPORTED;
        root_paddr = val.ov_paddr;
        if (root_paddr == 0 || root_paddr >= nx->block_count)
            return APFS_ERR_BOUNDS;
    }
    else if ((tree_type & APFS_OBJ_STORAGETYPE_MASK) == APFS_OBJ_PHYSICAL) {
        root_paddr = root_tree_oid;
        if (root_paddr >= nx->block_count)
            return APFS_ERR_BOUNDS;
    }
    else {
        return APFS_ERR_UNSUPPORTED;
    }
    if ((tree_type & APFS_OBJ_STORAGETYPE_MASK) == APFS_OBJ_VIRTUAL)
        err = apfs_btree_open_at(host, nx->block_size, root_tree_oid, root_paddr, APFS_TYPE_FSTREE,
                                 &vol->tree);
    else
        err = apfs_btree_open(host, nx->block_size, root_tree_oid, APFS_TYPE_FSTREE, &vol->tree);
    if (err != APFS_ERR_OK)
        return err;
    if (vol->tree.fixed)
        return APFS_ERR_CORRUPT;
    vol->host = host;
    vol->block_size = nx->block_size;
    vol->block_count = nx->block_count;
    vol->xid = nx->xid;
    vol->fs_oid = fs_oid;
    vol->omap_oid = omap_oid;
    vol->root_tree_oid = root_tree_oid;
    return APFS_ERR_OK;
}

int apfs_volume_walk(const struct apfs_volume *vol,
                     int (*cb)(const struct apfs_volume_entry *e, void *arg), void *arg)
{
    struct walk_ctx ctx;

    if (vol == NULL || cb == NULL || vol->host == NULL)
        return APFS_ERR_INVAL;
    ctx.vol = (struct apfs_volume *)vol;
    ctx.cb = cb;
    ctx.arg = arg;
    return apfs_btree_walk(&vol->tree, fs_walk_leaf, &ctx);
}

struct lookup_ctx {
    uint64_t dir_id;
    const uint8_t *name;
    size_t name_len;
    uint32_t hash;
    int case_insensitive;
    int found;
    struct apfs_drec drec;
    int err;
};

static int drec_key_parse(const uint8_t *key, uint32_t key_len, uint64_t *obj_id, uint32_t *nlh_out,
                          const uint8_t **name_out, uint32_t *name_len_out)
{
    uint64_t hdr;
    uint32_t nlh;
    uint32_t nlen;

    if (key_len < 12)
        return APFS_ERR_CORRUPT;
    hdr = apfs_le64(key);
    if ((uint32_t)apfs_jkey_type(hdr) != APFS_DIR_REC)
        return APFS_ERR_NOTFOUND;
    nlh = apfs_le32(key + 8);
    nlen = nlh & APFS_DREC_LEN_MASK;
    if (nlen == 0 || (uint64_t)12 + nlen > key_len)
        return APFS_ERR_CORRUPT;
    *obj_id = apfs_jkey_id(hdr);
    *nlh_out = nlh;
    *name_out = key + 12;
    *name_len_out = nlen;
    return APFS_ERR_OK;
}

static int fs_lookup_entry(const struct apfs_volume_entry *e, void *arg)
{
    struct lookup_ctx *ctx = arg;
    uint64_t obj_id;
    uint32_t nlh;
    uint32_t hash;
    const uint8_t *sname;
    uint32_t slen;
    int err;

    if (e->type != APFS_DIR_REC)
        return 0;
    err = drec_key_parse(e->key, e->key_len, &obj_id, &nlh, &sname, &slen);
    if (err == APFS_ERR_CORRUPT) {
        ctx->err = err;
        return err;
    }
    if (err != APFS_ERR_OK)
        return 0;
    if (obj_id != ctx->dir_id)
        return 0;
    hash = (nlh & APFS_DREC_HASH_MASK) >> APFS_DREC_HASH_SHIFT;
    if (hash != ctx->hash)
        return 0;
    if (slen > 0 && sname[slen - 1] == 0)
        slen--;
    if (!ctx->case_insensitive) {
        if (slen != ctx->name_len)
            return 0;
        {
            size_t i;
            for (i = 0; i < ctx->name_len; i++) {
                if (sname[i] != ctx->name[i])
                    return 0;
            }
        }
    }
    else {
        if (slen == 0)
            return 0;
    }
    if (e->val_len < sizeof(struct apfs_drec_val)) {
        ctx->err = APFS_ERR_CORRUPT;
        return APFS_ERR_CORRUPT;
    }
    ctx->drec.file_id = apfs_le64(e->val);
    ctx->drec.date_added = apfs_le64(e->val + 8);
    ctx->drec.flags = apfs_le16(e->val + 16);
    ctx->drec.name_hash = hash;
    ctx->drec.name_len = slen;
    ctx->found = 1;
    return 1;
}

int apfs_volume_lookup(const struct apfs_volume *vol, uint64_t dir_id, const uint8_t *name,
                       size_t name_len, struct apfs_drec *out)
{
    struct lookup_ctx ctx;
    uint32_t hash;
    int err;

    if (vol == NULL || vol->host == NULL || name == NULL || name_len == 0 || out == NULL ||
        dir_id == 0)
        return APFS_ERR_INVAL;
    if (name_len >= (1u << APFS_DREC_HASH_SHIFT))
        return APFS_ERR_INVAL;
    ctx.dir_id = dir_id;
    ctx.name = name;
    ctx.name_len = name_len;
    ctx.case_insensitive = (vol->incompat_flags & APFS_INCOMPAT_CASE_INSENSITIVE) != 0;
    ctx.found = 0;
    ctx.err = APFS_ERR_OK;
    err = apfs_name_hash_utf8(name, name_len, ctx.case_insensitive, &hash);
    if (err != APFS_ERR_OK)
        return err;
    ctx.hash = hash;
    {
        struct walk_ctx wctx;
        int rc;
        wctx.vol = (struct apfs_volume *)vol;
        wctx.cb = fs_lookup_entry;
        wctx.arg = &ctx;
        rc = apfs_btree_walk(&vol->tree, fs_walk_leaf, &wctx);
        if (ctx.err != APFS_ERR_OK)
            return ctx.err;
        if (rc < 0)
            return rc;
        if (rc == 0)
            return APFS_ERR_NOTFOUND;
    }
    if (!ctx.found)
        return APFS_ERR_NOTFOUND;
    *out = ctx.drec;
    return APFS_ERR_OK;
}

#define APFS_FILE_EXTENT_LEN_MASK 0x00ffffffffffffffull
#define APFS_XF_TYPE_DSTREAM 8u

struct listdir_ctx {
    uint64_t dir_id;
    apfs_dir_entry_cb cb;
    void *arg;
};

static int fs_listdir_entry(const struct apfs_volume_entry *e, void *arg)
{
    struct listdir_ctx *ctx = arg;
    uint64_t obj_id;
    uint32_t nlh;
    const uint8_t *sname;
    uint32_t slen;
    uint32_t name_len;
    struct apfs_drec drec;
    int err;
    int rc;

    if (e->type != APFS_DIR_REC)
        return 0;
    err = drec_key_parse(e->key, e->key_len, &obj_id, &nlh, &sname, &slen);
    if (err == APFS_ERR_CORRUPT)
        return APFS_ERR_CORRUPT;
    if (err != APFS_ERR_OK || obj_id != ctx->dir_id)
        return 0;
    if (e->val_len < sizeof(struct apfs_drec_val) || slen == 0 || sname[slen - 1] != 0)
        return APFS_ERR_CORRUPT;
    name_len = slen - 1;
    drec.file_id = apfs_le64(e->val + offsetof(struct apfs_drec_val, file_id));
    drec.date_added = apfs_le64(e->val + offsetof(struct apfs_drec_val, date_added));
    drec.flags = apfs_le16(e->val + offsetof(struct apfs_drec_val, flags));
    drec.name_hash = nlh >> APFS_DREC_HASH_SHIFT;
    drec.name_len = name_len;
    rc = ctx->cb(sname, name_len, &drec, ctx->arg);
    if (rc < 0)
        return rc;
    if (rc != 0)
        return 1;
    return 0;
}

int apfs_volume_listdir(const struct apfs_volume *vol, uint64_t dir_id, apfs_dir_entry_cb cb,
                        void *arg)
{
    struct listdir_ctx ctx;
    int rc;

    if (vol == NULL || vol->host == NULL || cb == NULL || dir_id == 0)
        return APFS_ERR_INVAL;
    ctx.dir_id = dir_id;
    ctx.cb = cb;
    ctx.arg = arg;
    rc = apfs_volume_walk(vol, fs_listdir_entry, &ctx);
    if (rc < 0)
        return rc;
    return APFS_ERR_OK;
}

struct stat_ctx {
    uint64_t ino;
    int found;
    struct apfs_file_info info;
};

static int xfield_find(const uint8_t *val, uint32_t val_len, uint32_t base, uint8_t want,
                       const uint8_t **data, uint32_t *size)
{
    uint32_t num;
    uint32_t i;
    uint64_t off;
    const uint8_t *arr;

    if (val_len < base)
        return APFS_ERR_CORRUPT;
    if (val_len == base)
        return APFS_ERR_NOTFOUND;
    if (val_len - base < 4)
        return APFS_ERR_CORRUPT;
    num = apfs_le16(val + base);
    if (num == 0 || num > (val_len - base - 4) / 4)
        return APFS_ERR_CORRUPT;
    arr = val + base + 4;
    off = (uint64_t)base + 4 + (uint64_t)num * 4;
    if (off > val_len)
        return APFS_ERR_CORRUPT;
    for (i = 0; i < num; i++) {
        uint32_t fsize = apfs_le16(arr + 4u * i + 2);

        if (off > val_len || (uint64_t)fsize > (uint64_t)val_len - off)
            return APFS_ERR_CORRUPT;
        if (arr[4u * i] == want) {
            *data = val + off;
            *size = fsize;
            return APFS_ERR_OK;
        }
        off += ((uint64_t)fsize + 7) & ~(uint64_t)7;
    }
    return APFS_ERR_NOTFOUND;
}

static int fs_stat_entry(const struct apfs_volume_entry *e, void *arg)
{
    struct stat_ctx *ctx = arg;
    const uint8_t *data;
    uint32_t size;
    int err;

    if (e->type != APFS_INODE || e->obj_id != ctx->ino)
        return 0;
    if (e->val_len < sizeof(struct apfs_inode_val))
        return APFS_ERR_CORRUPT;
    ctx->info.parent_id = apfs_le64(e->val + offsetof(struct apfs_inode_val, parent_id));
    ctx->info.private_id = apfs_le64(e->val + offsetof(struct apfs_inode_val, private_id));
    ctx->info.mode = apfs_le16(e->val + offsetof(struct apfs_inode_val, mode));
    ctx->info.size = 0;
    err = xfield_find(e->val, e->val_len, (uint32_t)sizeof(struct apfs_inode_val),
                      APFS_XF_TYPE_DSTREAM, &data, &size);
    if (err == APFS_ERR_OK) {
        if (size < 8)
            return APFS_ERR_CORRUPT;
        ctx->info.size = apfs_le64(data);
    }
    else if (err != APFS_ERR_NOTFOUND) {
        return err;
    }
    ctx->found = 1;
    return 1;
}

int apfs_volume_stat(const struct apfs_volume *vol, uint64_t ino, struct apfs_file_info *out)
{
    struct stat_ctx ctx;
    int rc;

    if (vol == NULL || vol->host == NULL || out == NULL || ino == 0)
        return APFS_ERR_INVAL;
    ctx.ino = ino;
    ctx.found = 0;
    ctx.info.size = 0;
    ctx.info.parent_id = 0;
    ctx.info.private_id = 0;
    ctx.info.mode = 0;
    rc = apfs_volume_walk(vol, fs_stat_entry, &ctx);
    if (rc < 0)
        return rc;
    if (!ctx.found)
        return APFS_ERR_NOTFOUND;
    *out = ctx.info;
    return APFS_ERR_OK;
}

struct read_ctx {
    const struct apfs_host *host;
    uint64_t stream_id;
    uint64_t start;
    uint64_t end;
    uint64_t block_count;
    uint32_t block_size;
    uint8_t *dst;
    int err;
};

static int fs_read_entry(const struct apfs_volume_entry *e, void *arg)
{
    struct read_ctx *ctx = arg;
    uint64_t logical;
    uint64_t length;
    uint64_t paddr;
    uint64_t seg_start;
    uint64_t seg_end;
    uint64_t pos;
    uint8_t *block;
    int err;
    int rc;

    if (e->type != APFS_FILE_EXTENT || e->obj_id != ctx->stream_id)
        return 0;
    if (e->key_len < 16 || e->val_len < 24)
        return APFS_ERR_CORRUPT;
    logical = apfs_le64(e->key + 8);
    length = apfs_le64(e->val) & APFS_FILE_EXTENT_LEN_MASK;
    paddr = apfs_le64(e->val + 8);
    if (length == 0 || length > UINT64_MAX - logical)
        return APFS_ERR_CORRUPT;
    seg_start = logical > ctx->start ? logical : ctx->start;
    seg_end = logical + length < ctx->end ? logical + length : ctx->end;
    if (seg_start >= seg_end || paddr == 0)
        return 0;
    block = ctx->host->alloc(ctx->block_size);
    if (block == NULL)
        return APFS_ERR_NOMEM;
    err = APFS_ERR_OK;
    pos = seg_start;
    while (pos < seg_end) {
        uint64_t rel = pos - logical;
        uint64_t blk_index = rel / ctx->block_size;
        uint32_t in_blk = (uint32_t)(rel % ctx->block_size);
        uint64_t pb;
        uint64_t rem;
        uint32_t chunk;
        uint8_t *d;
        uint32_t j;

        if (blk_index > UINT64_MAX - paddr) {
            err = APFS_ERR_BOUNDS;
            break;
        }
        pb = paddr + blk_index;
        if (pb >= ctx->block_count) {
            err = APFS_ERR_BOUNDS;
            break;
        }
        rc = ctx->host->read_blocks(ctx->host->dev, pb, 1, block);
        if (rc != 0) {
            err = APFS_ERR_IO;
            break;
        }
        chunk = ctx->block_size - in_blk;
        rem = seg_end - pos;
        if ((uint64_t)chunk > rem)
            chunk = (uint32_t)rem;
        d = ctx->dst + (size_t)(pos - ctx->start);
        for (j = 0; j < chunk; j++)
            d[j] = block[in_blk + j];
        pos += chunk;
    }
    ctx->host->free(block, ctx->block_size);
    if (err != APFS_ERR_OK) {
        ctx->err = err;
        return err;
    }
    return 0;
}

int apfs_volume_read(const struct apfs_volume *vol, uint64_t file_id, uint64_t offset, void *buf,
                     size_t len, size_t *out_len)
{
    struct apfs_file_info info;
    struct read_ctx ctx;
    uint64_t n;
    uint8_t *dst = buf;
    size_t i;
    int rc;

    if (vol == NULL || vol->host == NULL || buf == NULL || out_len == NULL || file_id == 0)
        return APFS_ERR_INVAL;
    *out_len = 0;
    rc = apfs_volume_stat(vol, file_id, &info);
    if (rc != APFS_ERR_OK)
        return rc;
    if (len == 0 || offset >= info.size)
        return APFS_ERR_OK;
    n = info.size - offset;
    if ((uint64_t)len < n)
        n = len;
    for (i = 0; i < (size_t)n; i++)
        dst[i] = 0;
    ctx.host = vol->host;
    ctx.stream_id = info.private_id;
    ctx.start = offset;
    ctx.end = offset + n;
    ctx.block_count = vol->block_count;
    ctx.block_size = vol->block_size;
    ctx.dst = dst;
    ctx.err = APFS_ERR_OK;
    rc = apfs_volume_walk(vol, fs_read_entry, &ctx);
    if (ctx.err != APFS_ERR_OK)
        return ctx.err;
    if (rc < 0)
        return rc;
    *out_len = (size_t)n;
    return APFS_ERR_OK;
}
