# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The ravynOS Authors
import struct, sys, json, unicodedata, os

M32 = 0xffffffff

def fletcher64(b):
    s1 = s2 = 0
    for (w,) in struct.iter_unpack('<I', b[8:]):
        s1 = (s1 + w) % M32
        s2 = (s2 + s1) % M32
    c1 = M32 - ((s1 + s2) % M32)
    c2 = M32 - ((s1 + c1) % M32)
    return (c2 << 32) | c1

_T = []
for n in range(256):
    c = n
    for _ in range(8):
        c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
    _T.append(c)

def crc32c(b, c=0xffffffff):
    for x in b:
        c = _T[(c ^ x) & 0xff] ^ (c >> 8)
    return c ^ 0xffffffff

def name_hash(name, fold):
    s = unicodedata.normalize('NFD', name)
    if fold:
        s = unicodedata.normalize('NFD', s.casefold())
    u = s.encode('utf-32-le')
    return (~crc32c(u) & M32) & 0x3fffff

class C:
    def __init__(s, path):
        s.f = open(path, 'rb')
        s.bs = 4096
        s.bs = struct.unpack_from('<I', s.blk(0), 36)[0]
        s.sb0 = s.blk(0)

    def blk(s, n, cnt=1):
        s.f.seek(n * s.bs)
        return s.f.read(s.bs * cnt)

    @staticmethod
    def hdr(b):
        ck, oid, xid, t, st = struct.unpack_from('<QQQII', b, 0)
        return dict(cksum_ok=ck == fletcher64(b), oid=oid, xid=xid, type=t & 0xffff, tflags=hex(t >> 16), subtype=st)

    def nx(s, b):
        f = struct.unpack_from('<4sIQQQQ16sQQIIQQIIIIIIQQQII', b, 32)
        k = 'magic bs bc features ro_compat incompat uuid next_oid next_xid xp_desc_blocks xp_data_blocks xp_desc_base xp_data_base xp_desc_next xp_data_next xp_desc_index xp_desc_len xp_data_index xp_data_len spaceman_oid omap_oid reaper_oid test_type max_fs'.split()
        d = dict(zip(k, f))
        d['uuid'] = d['uuid'].hex()
        d['magic'] = d['magic'].decode('latin1')
        d['fs_oid'] = [x for x in struct.unpack_from('<100Q', b, 184) if x]
        d['keylocker'] = struct.unpack_from('<QQ', b, 1296)
        d['efi_jumpstart'] = struct.unpack_from('<Q', b, 1272)[0]
        return d

    def checkpoints(s):
        sb = s.nx(s.sb0)
        out = []
        base, n = sb['xp_desc_base'], sb['xp_desc_blocks'] & 0x7fffffff
        for i in range(n):
            b = s.blk(base + i)
            h = s.hdr(b)
            e = dict(idx=i, **h)
            if h['type'] == 1 and b[32:36] == b'NXSB':
                e.update({k: v for k, v in s.nx(b).items() if k in ('next_xid', 'omap_oid', 'xp_desc_index', 'xp_desc_len', 'xp_data_index', 'xp_data_len')})
            elif h['type'] == 0xc:
                fl, cnt = struct.unpack_from('<II', b, 32)
                e['map'] = [dict(zip('type subtype size fs_oid oid paddr'.split(), struct.unpack_from('<IIIxxxxQQQ', b, 40 + 40 * j))) for j in range(cnt)]
                e['cpm_flags'] = fl
            if h['type']:
                out.append(e)
        return sb, out

    def latest_nx(s):
        sb, cps = s.checkpoints()
        best = max((c for c in cps if c['type'] == 1 and c['cksum_ok'] and 'next_xid' in c), key=lambda c: c['xid'])
        return s.nx(s.blk(sb['xp_desc_base'] + best['idx'])), cps

    def node(s, b):
        fl, lvl, nk = struct.unpack_from('<HHI', b, 32)
        to, tl = struct.unpack_from('<HH', b, 40)
        ks = 56 + to + tl
        ve = len(b) - (40 if fl & 1 else 0)
        items = []
        for i in range(nk):
            if fl & 4:
                ko, vo = struct.unpack_from('<HH', b, 56 + to + 4 * i)
                kl = vl = None
            else:
                ko, kl, vo, vl = struct.unpack_from('<HHHH', b, 56 + to + 8 * i)
            items.append((ks + ko, kl, ve - vo if vo != 0xffff else None, vl))
        info = None
        if fl & 1:
            info = dict(zip('flags node_size key_size val_size longest_key longest_val key_count node_count'.split(), struct.unpack_from('<IIIIIIQQ', b, len(b) - 40)))
        return dict(flags=fl, level=lvl, nkeys=nk, toc_len=tl, items=items, info=info)

    def omap(s, oid):
        b = s.blk(oid)
        fl, sc, tt, stt, toid, stoid = struct.unpack_from('<IIIIQQ', b, 32)
        m = {}
        stats = dict(om_flags=fl, snap_count=sc, tree_type=hex(tt), tree_oid=toid, snapshot_tree_oid=stoid, nodes=[])
        def walk(p):
            nb = s.blk(p)
            n = s.node(nb)
            stats['nodes'].append(dict(paddr=p, level=n['level'], nkeys=n['nkeys'], flags=n['flags'], toc_len=n['toc_len'], info=n['info'], cksum_ok=s.hdr(nb)['cksum_ok']))
            for ko, _, vo, _ in n['items']:
                k_oid, k_xid = struct.unpack_from('<QQ', nb, ko)
                if n['level']:
                    walk(struct.unpack_from('<Q', nb, vo)[0])
                else:
                    vf, vs, pa = struct.unpack_from('<IIQ', nb, vo)
                    m.setdefault(k_oid, []).append((k_xid, pa, vf, vs))
        walk(toid)
        return m, stats

    @staticmethod
    def resolve(m, oid, xid=1 << 63):
        c = [e for e in m.get(oid, []) if e[0] <= xid]
        return max(c)[1] if c else None

    def apsb(s, b):
        d = dict(magic=b[32:36].decode('latin1'))
        d['fs_index'], d['features'], d['ro_compat'], d['incompat'] = struct.unpack_from('<IQQQ', b, 36)
        d['root_tree_type'], d['extentref_tree_type'], d['snap_meta_tree_type'] = [hex(x) for x in struct.unpack_from('<III', b, 116)]
        k = 'omap_oid root_tree_oid extentref_tree_oid snap_meta_tree_oid revert_to_xid revert_to_sblock_oid next_obj_id num_files num_directories num_symlinks num_other num_snapshots'.split()
        d.update(zip(k, struct.unpack_from('<12Q', b, 128)))
        d['fs_flags'] = hex(struct.unpack_from('<Q', b, 264)[0])
        d['formatted_by'] = b[272:304].split(b'\0')[0].decode('latin1')
        d['modified_by'] = [b[320 + 48 * i:352 + 48 * i].split(b'\0')[0].decode('latin1') for i in range(8) if b[320 + 48 * i]]
        d['volname'] = b[704:960].split(b'\0')[0].decode('utf-8', 'replace')
        d['role'] = hex(struct.unpack_from('<H', b, 964)[0])
        d['snap_meta_ext_oid'], = struct.unpack_from('<Q', b, 1000)
        d['fext_tree_oid'], d['fext_tree_type'] = struct.unpack_from('<QI', b, 1032)
        return d

    def fstree(s, root, vm, physical=False):
        recs, nodes = [], []
        def walk(p):
            nb = s.blk(p)
            n = s.node(nb)
            nodes.append(dict(level=n['level'], nkeys=n['nkeys'], flags=n['flags'], info=n['info'], cksum_ok=s.hdr(nb)['cksum_ok'], subtype=s.hdr(nb)['subtype']))
            for ko, kl, vo, vl in n['items']:
                k = nb[ko:ko + kl]
                if n['level']:
                    ch = struct.unpack_from('<Q', nb, vo)[0]
                    walk(ch if physical else s.resolve(vm, ch))
                else:
                    recs.append((k, nb[vo:vo + vl] if vo is not None else b''))
        walk(root if physical else s.resolve(vm, root))
        return recs, nodes

def xfields(b):
    if len(b) < 4:
        return []
    n, used = struct.unpack_from('<HH', b, 0)
    hd = [struct.unpack_from('<BBH', b, 4 + 4 * i) for i in range(n)]
    off = 4 + 4 * n
    out = []
    for t, fl, sz in hd:
        out.append(dict(type=t, flags=fl, size=sz, data=b[off:off + sz]))
        off += (sz + 7) & ~7
    return out

TN = {1: 'SNAP_META', 2: 'PHYS_EXT', 3: 'INODE', 4: 'XATTR', 5: 'SIB_LINK', 6: 'DSTREAM_ID', 7: 'CRYPTO', 8: 'FILE_EXT', 9: 'DREC', 10: 'DIR_STATS', 11: 'SNAP_NAME', 12: 'SIB_MAP', 13: 'FILE_INFO'}

def decode(k, v, fold):
    oat, = struct.unpack_from('<Q', k, 0)
    oid, t = oat & ((1 << 60) - 1), oat >> 60
    r = dict(oid=oid, t=TN.get(t, t))
    if t == 9:
        lh, = struct.unpack_from('<I', k, 8)
        raw = k[12:12 + (lh & 0x3ff)]
        nm = raw.rstrip(b'\0').decode('utf-8', 'surrogateescape')
        fid, da, fl = struct.unpack_from('<QQH', v, 0)
        h_nf = name_hash(nm, False)
        h_f = name_hash(nm, True)
        r.update(name=nm, name_hex=raw.hex(), stored_hash=hex(lh >> 10), hash_nofold=hex(h_nf), hash_fold=hex(h_f), hash_ok=(lh >> 10) == (h_f if fold else h_nf), file_id=fid, dtype=fl & 0xf, xf=[(x['type'], x['data'].hex()) for x in xfields(v[18:])])
    elif t == 3:
        f = struct.unpack_from('<QQQQQQQIIIIIIHHQ', v, 0)
        r.update(parent=f[0], private_id=f[1], internal_flags=hex(f[6]), nlink=f[7], bsd_flags=hex(f[10]), mode=oct(f[13]), uncompressed_size=f[15])
        r['xf'] = [dict(type=x['type'], flags=x['flags'], size=x['size'], hex=x['data'][:48].hex()) for x in xfields(v[92:])]
    elif t == 4:
        nl, = struct.unpack_from('<H', k, 8)
        fl, dl = struct.unpack_from('<HH', v, 0)
        r.update(name=k[10:10 + nl].rstrip(b'\0').decode(), flags=fl, kind='dstream' if fl & 1 else 'embedded', xdata_len=dl, xdata_head=v[4:4 + min(dl, 48)].hex())
        if fl & 1:
            r['dstream'] = dict(zip('xattr_obj_id size alloced_size'.split(), struct.unpack_from('<QQQ', v, 4)))
    elif t == 8:
        la, = struct.unpack_from('<Q', k, 8)
        lf, pb, cid = struct.unpack_from('<QQQ', v, 0)
        r.update(logical=la, length=lf & ((1 << 56) - 1), eflags=lf >> 56, phys=pb, crypto_id=cid)
    elif t == 2:
        lk, own, rc = struct.unpack_from('<QQi', v, 0)
        r.update(blocks=lk & ((1 << 60) - 1), kind=lk >> 60, owner=own, refcnt=rc)
    elif t == 6:
        r['refcnt'], = struct.unpack_from('<I', v, 0)
    elif t == 5:
        sid, = struct.unpack_from('<Q', k, 8)
        par, nl = struct.unpack_from('<QH', v, 0)
        r.update(sibling_id=sid, parent=par, name=v[10:10 + nl].rstrip(b'\0').decode())
    elif t == 12:
        r['file_id'], = struct.unpack_from('<Q', v, 0)
    elif t == 1:
        f = struct.unpack_from('<QQQQQIIH', v, 0)
        r.update(xid=oid, extentref_tree_oid=f[0], sblock_oid=f[1], inum=f[4], extentref_tree_type=hex(f[5]), flags=f[6], name=v[50:50 + f[7]].rstrip(b'\0').decode())
    elif t == 11:
        nl, = struct.unpack_from('<H', k, 8)
        r.update(name=k[10:10 + nl].rstrip(b'\0').decode(), snap_xid=struct.unpack_from('<Q', v, 0)[0])
    else:
        r['khex'] = k[8:40].hex()
        r['vhex'] = v[:48].hex()
    return r

def analyse(path):
    c = C(path)
    nx, cps = c.latest_nx()
    om, oms = c.omap(nx['omap_oid'])
    out = dict(image=os.path.basename(path), size=os.path.getsize(path), nx=nx, checkpoints=cps, container_omap=oms, volumes=[])
    for vo in nx['fs_oid']:
        vb = c.blk(c.resolve(om, vo))
        v = c.apsb(vb)
        v['hdr'] = c.hdr(vb)
        vm, vms = c.omap(v['omap_oid'])
        v['omap'] = {k: vms[k] for k in ('om_flags', 'snap_count', 'tree_type', 'snapshot_tree_oid')} | {'nodes': vms['nodes'][:4], 'entries': len(vm)}
        fold = bool(v['incompat'] & 1)
        recs, nodes = c.fstree(v['root_tree_oid'], vm)
        v['fs_nodes'] = nodes[:6]
        v['records'] = [decode(k, val, fold) for k, val in recs]
        if v['extentref_tree_oid']:
            er, _ = c.fstree(v['extentref_tree_oid'], vm, physical=True)
            v['extentref'] = [decode(k, val, fold) for k, val in er]
        if v['snap_meta_tree_oid']:
            sm, _ = c.fstree(v['snap_meta_tree_oid'], vm, physical=True)
            v['snap_meta'] = [decode(k, val, fold) for k, val in sm]
        out['volumes'].append(v)
    return out

def corrupt(variant, path):
    if variant == 'clean':
        return
    c = C(path)
    nx, cps = c.latest_nx()
    best = max((e for e in cps if e['type'] == 1 and 'next_xid' in e), key=lambda e: e['xid'])
    if variant == 'nxsb_latest':
        blk = c.nx(c.sb0)['xp_desc_base'] + best['idx']
    elif variant == 'omap_node':
        blk = c.omap(nx['omap_oid'])[1]['tree_oid']
    elif variant == 'fsroot':
        om, _ = c.omap(nx['omap_oid'])
        v = c.apsb(c.blk(c.resolve(om, nx['fs_oid'][0])))
        vm, _ = c.omap(v['omap_oid'])
        blk = c.resolve(vm, v['root_tree_oid'])
    off = blk * c.bs + 200
    with open(path, 'r+b') as f:
        f.seek(off)
        x = f.read(1)
        f.seek(off)
        f.write(bytes([x[0] ^ 0xff]))
    print(json.dumps(dict(variant=variant, block=blk, offset=off, latest_xid=best['xid'])))

def selftest():
    assert crc32c(b'123456789') == 0xE3069283
    b = bytearray(64)
    b[8:] = bytes(range(56))
    struct.pack_into('<Q', b, 0, fletcher64(b))
    assert C.hdr(bytes(b))['cksum_ok']

if __name__ == '__main__':
    selftest()
    args = sys.argv[1:]
    if args and args[0] == '--corrupt':
        corrupt(args[1], args[2])
        sys.exit(0)
    if args and args[0] == '--root-out':
        d = args[1]
        args = sorted(os.path.join(d, f) for f in os.listdir(d) if f.endswith('.img'))
    for a in args:
        try:
            r = analyse(a)
        except Exception as e:
            r = dict(image=a, error=repr(e))
        print(json.dumps(r, default=str))
