"""Minimal InstallShield 6+ cabinet reader (data1.hdr + dataN.cab).
usage: iscab.py <cd_dir_with_hdr> list
       iscab.py <hdr_dir> extract <outdir> <regex> [extra_cab_dirs...]
"""
import os, re, struct, sys, zlib

def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def u32(b, o): return struct.unpack_from('<I', b, o)[0]
def u64(b, o): return struct.unpack_from('<Q', b, o)[0]
def cstr(b, o): return b[o:b.index(b'\0', o)].decode('latin1')

def load(hdr_path):
    h = open(hdr_path, 'rb').read()
    assert u32(h, 0) == 0x28635349, 'bad sig'
    cd = u32(h, 12)
    fto = u32(h, cd + 0x0c)
    dcount = u32(h, cd + 0x1c)
    fcount = u32(h, cd + 0x28)
    fto2 = u32(h, cd + 0x2c)
    base = cd + fto
    dirs = [cstr(h, base + u32(h, base + 4 * i)) for i in range(dcount)]
    files = []
    for i in range(fcount):
        p = base + fto2 + i * 0x57
        flags = u16(h, p); exp = u64(h, p + 2); comp = u64(h, p + 10); off = u64(h, p + 18)
        q = p + 26 + 32
        name_off = u32(h, q); di = u16(h, q + 4)
        q += 6 + 12 + 9
        vol = u16(h, q)
        if flags & 8 or name_off == 0:  # invalid
            continue
        name = cstr(h, base + name_off)
        files.append(dict(name=name, dir=dirs[di] if di < len(dirs) else '', flags=flags,
                          exp=exp, comp=comp, off=off, vol=vol, idx=i))
    return files

class Vols:
    def __init__(self, dirs):
        self.dirs = dirs
    def path(self, v):
        for d in self.dirs:
            p = os.path.join(d, 'data%d.cab' % v)
            if os.path.exists(p): return p
        raise FileNotFoundError('data%d.cab' % v)
    def header(self, v):
        b = open(self.path(v), 'rb').read(0x60)
        o = 20
        return dict(data_off=u32(b, o), first=u32(b, o + 8), last=u32(b, o + 12),
                    first_off=u64(b, o + 16), first_exp=u64(b, o + 24), first_comp=u64(b, o + 32),
                    last_off=u64(b, o + 40), last_exp=u64(b, o + 48), last_comp=u64(b, o + 56))

def read_raw(vols, f):
    """Return the compressed (or stored) byte stream, following volume splits."""
    v = f['vol']; need = f['comp'] if f['flags'] & 4 else f['exp']
    out = bytearray()
    hd = vols.header(v)
    if hd['last'] == f['idx'] and hd['last_comp'] and hd['last_comp'] < need:
        off, size = hd['last_off'], hd['last_comp'] if f['flags'] & 4 else hd['last_exp']
    else:
        off, size = f['off'], need
    while True:
        with open(vols.path(v), 'rb') as fh:
            fh.seek(off); out += fh.read(size)
        if len(out) >= need: return bytes(out[:need])
        v += 1; hd = vols.header(v)
        off = hd['first_off']
        size = hd['first_comp'] if f['flags'] & 4 else hd['first_exp']

def decode(raw, f):
    if not (f['flags'] & 4): return raw
    out = bytearray(); p = 0
    while p < len(raw) and len(out) < f['exp']:
        n = u16(raw, p); p += 2
        out += zlib.decompressobj(-15).decompress(raw[p:p + n]); p += n
    return bytes(out)

def main():
    hdr_dir = sys.argv[1]; files = load(os.path.join(hdr_dir, 'data1.hdr'))
    if sys.argv[2] == 'list':
        for f in files:
            print('%10d v%d %s\\%s' % (f['exp'], f['vol'], f['dir'], f['name']))
        return
    outdir, rx = sys.argv[3], re.compile(sys.argv[4], re.I)
    vols = Vols([hdr_dir] + sys.argv[5:])
    for f in files:
        rel = (f['dir'] + '\\' + f['name']).lstrip('\\')
        if not rx.search(rel): continue
        data = decode(read_raw(vols, f), f)
        dst = os.path.join(outdir, *rel.split('\\'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, 'wb').write(data)
        print('%s %d/%d %s' % ('OK ' if len(data) == f['exp'] else 'BAD', len(data), f['exp'], rel))

main()
