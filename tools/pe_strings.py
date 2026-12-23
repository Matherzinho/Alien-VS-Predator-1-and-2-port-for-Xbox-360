#!/usr/bin/env python3
"""Lista os blocos RT_STRING (id, idioma, tamanho) de uma DLL/exe PE32 e, com --id N, imprime a string N."""
import struct
import sys


def main():
    d = open(sys.argv[1], 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    nsec, = struct.unpack_from('<H', d, pe + 6)
    optsz, = struct.unpack_from('<H', d, pe + 20)
    opt = pe + 24
    rva, size = struct.unpack_from('<II', d, opt + 96 + 16)
    secs = []
    for i in range(nsec):
        s = opt + optsz + 40 * i
        vsz, va, rsz, raw = struct.unpack_from('<IIII', d, s + 8)
        secs.append((va, max(vsz, rsz), raw))

    def off(r):
        for va, sz, raw in secs:
            if va <= r < va + sz:
                return r - va + raw
        raise ValueError(r)

    base = off(rva)

    def entries(o):
        n1, n2 = struct.unpack_from('<HH', d, o + 12)
        out = []
        for i in range(n1 + n2):
            nm, tg = struct.unpack_from('<II', d, o + 16 + 8 * i)
            out.append((nm, tg))
        return out

    blocks = {}
    for tid, tg in entries(base):
        if tid != 6:
            continue
        for bid, tg2 in entries(base + (tg & 0x7FFFFFFF)):
            for lang, tg3 in entries(base + (tg2 & 0x7FFFFFFF)):
                dr, dsz, _, _ = struct.unpack_from('<IIII', d, base + tg3)
                blocks.setdefault(bid, []).append((lang, off(dr), dsz))
    if len(sys.argv) > 3 and sys.argv[2] == '--id':
        n = int(sys.argv[3])
        for lang, o, sz in blocks.get((n >> 4) + 1, []):
            p = o
            for _ in range(n & 15):
                p += 2 + 2 * struct.unpack_from('<H', d, p)[0]
            ln = struct.unpack_from('<H', d, p)[0]
            print(lang, repr(d[p + 2:p + 2 + 2 * ln].decode('utf-16-le')))
        return
    ids = sorted(blocks)
    print(len(ids), 'blocos; ids', ids[:5], '...', ids[-5:])
    for b in ids[:3] + ids[-3:]:
        print(b, blocks[b])


main()
