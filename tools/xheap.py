#!/usr/bin/env python3
"""Percorre o heap (newlib/dlmalloc, 32 bits BE) de um dump completo do Xbox 360.
Uso: xheap.py dump base fim_hex   (heap_base e heap_break; leia com --sym addr antes)
     xheap.py dump --words addr n | --regions
"""
import collections, mmap, struct, sys

f = open(sys.argv[1], 'rb')
m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
_, _, ns, dr = struct.unpack('<4sIII', m[:16])
mem = []
for i in range(ns):
    t, size, rva = struct.unpack('<III', m[dr + 12 * i:dr + 12 * i + 12])
    if t == 9:
        n, off = struct.unpack('<QQ', m[rva:rva + 16])
        for k in range(n):
            s, d = struct.unpack('<QQ', m[rva + 16 + 16 * k:rva + 32 + 16 * k])
            mem.append((s & 0xffffffff, d, off)); off += d
mem.sort()

def rd(a, n):
    import bisect
    out = []
    i = bisect.bisect_right([x[0] for x in mem], a) - 1
    while n and 0 <= i < len(mem):
        s, d, o = mem[i]
        if not s <= a < s + d: break
        k = min(n, s + d - a); out.append(m[o + a - s:o + a - s + k]); a += k; n -= k; i += 1
    return b''.join(out)

if sys.argv[2] == '--regions':
    run = None
    for s, d, o in mem:
        if run and run[0] + run[1] == s: run[1] += d
        else:
            if run and run[1] >= 1 << 18: print('%08x %8d KB' % (run[0], run[1] >> 10))
            run = [s, d]
    print('%08x %8d KB' % (run[0], run[1] >> 10)); sys.exit()
if sys.argv[2] == '--words':
    a = int(sys.argv[3], 16); b = rd(a, 4 * int(sys.argv[4]))
    for i in range(0, len(b), 16): print('%08x  %s  %r' % (a + i, b[i:i + 16].hex(' ', 4), b[i:i + 16]))
    sys.exit()

base, end = int(sys.argv[2], 16), int(sys.argv[3], 16)
h = rd(base, end - base)
print('heap lido: %d KB de %d KB' % (len(h) >> 10, (end - base) >> 10))
p = 0
while p < 64 and struct.unpack_from('>I', h, p + 4)[0] & ~7 == 0: p += 4
used = collections.Counter(); cnt = collections.Counter(); free = 0; big = []
while p + 8 <= len(h):
    sz = struct.unpack_from('>I', h, p + 4)[0]; s = sz & ~7
    if s < 16 or p + s > len(h): print('parou em %08x size %08x' % (base + p, sz)); break
    inuse = p + s + 8 <= len(h) and struct.unpack_from('>I', h, p + s + 4)[0] & 1
    if inuse:
        used[s] += s; cnt[s] += 1
        if s > 200000: big.append((s, base + p + 8, h[p + 8:p + 40]))
    else: free += s
    p += s
print('usado %d KB livre %d KB' % (sum(used.values()) >> 10, free >> 10))
for s, t in used.most_common(40): print('%9d x %-6d = %8d KB' % (s, cnt[s], t >> 10))
print('--- maiores')
for s, a, b in sorted(big, key=lambda x: -x[0])[:50]: print('%9d %08x %s %r' % (s, a, b[:16].hex(' ', 4), b))
