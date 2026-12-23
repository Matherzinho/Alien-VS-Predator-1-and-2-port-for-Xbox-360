#!/usr/bin/env python3
"""Le um minidump do Xbox 360 (Xenon Error Reporting, formato MDMP little-endian).

Imprime a excecao, os modulos e, com o contexto da thread (PowerPC, big-endian), LR/CTR/r1 e uma
caminhada pela pilha (back chain), procurando enderecos de codigo do default.xex nos quadros.

Uso: xdmp.py arquivo.dmp [ini_codigo fim_codigo]
"""
import struct
import sys


def rd(f, off, n):
    f.seek(off)
    return f.read(n)


def main():
    path = sys.argv[1]
    lo = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0x82000000
    hi = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x84000000
    f = open(path, 'rb')
    sig, ver, nstreams, dirrva = struct.unpack('<4sIII', rd(f, 0, 16))
    streams = {}
    for i in range(nstreams):
        t, size, rva = struct.unpack('<III', rd(f, dirrva + 12 * i, 12))
        streams.setdefault(t, []).append((size, rva))
    print('streams:', sorted(streams))

    # Memoria: MemoryList (5) e Memory64List (9)
    mem = []
    for size, rva in streams.get(5, []):
        n, = struct.unpack('<I', rd(f, rva, 4))
        for i in range(n):
            start, dsize, drva = struct.unpack('<QII', rd(f, rva + 4 + 16 * i, 16))
            mem.append((start, dsize, drva))
    for size, rva in streams.get(9, []):
        n, base = struct.unpack('<QQ', rd(f, rva, 16))
        off = base
        for i in range(n):
            start, dsize = struct.unpack('<QQ', rd(f, rva + 16 + 16 * i, 16))
            mem.append((start, dsize, off))
            off += dsize

    def read_mem(addr, n):
        for start, dsize, drva in mem:
            if start <= addr and addr + n <= start + dsize:
                return rd(f, drva + addr - start, n)
        return None

    def be32(addr):
        b = read_mem(addr, 4)
        return struct.unpack('>I', b)[0] if b else None

    for size, rva in streams.get(4, []):
        n, = struct.unpack('<I', rd(f, rva, 4))
        for i in range(n):
            base, msize = struct.unpack('<QI', rd(f, rva + 4 + 108 * i, 12))
            print('modulo base %08x tamanho %08x' % (base, msize))

    ctx = None
    for size, rva in streams.get(6, []):
        tid, _, code, flags, rec, addr, nparams, _ = struct.unpack('<IIIIQQII', rd(f, rva, 40))
        params = struct.unpack('<15Q', rd(f, rva + 40, 120))
        csize, crva = struct.unpack('<II', rd(f, rva + 160, 8))
        print('excecao thread %d codigo %08x endereco %08x params %s' % (tid, code, addr,
              ' '.join('%x' % p for p in params[:nparams])))
        ctx = rd(f, crva, csize)
        print('contexto %d bytes' % csize)

    if ctx:
        # Procura no contexto palavras que parecam enderecos de codigo e a pilha (0x7xxxxxxx).
        words = [struct.unpack('>I', ctx[i:i + 4])[0] for i in range(0, len(ctx) - 3, 4)]
        code_words = [(i * 4, w) for i, w in enumerate(words) if lo <= w < hi]
        stack_words = [(i * 4, w) for i, w in enumerate(words) if 0x70000000 <= w < 0x80000000]
        print('contexto: palavras de codigo', ' '.join('%x@%x' % (w, o) for o, w in code_words))
        print('contexto: palavras de pilha', ' '.join('%x@%x' % (w, o) for o, w in stack_words[:12]))
        # Caminhada pela pilha a partir de cada candidato a r1
        seen = set()
        for _, sp in stack_words[:6]:
            chain = []
            cur = sp
            for _ in range(48):
                if cur in seen or cur is None:
                    break
                seen.add(cur)
                nxt = be32(cur)
                lr = be32(cur - 8) if cur else None
                if lr and lo <= lr < hi:
                    chain.append(lr)
                for k in range(0, 0x60, 4):
                    w = be32(cur + k)
                    if w and lo <= w < hi and w not in chain:
                        chain.append(w)
                        break
                if not nxt or nxt <= cur:
                    break
                cur = nxt
            if chain:
                print('pilha a partir de %08x: %s' % (sp, ' '.join('%08x' % c for c in chain)))


main()
