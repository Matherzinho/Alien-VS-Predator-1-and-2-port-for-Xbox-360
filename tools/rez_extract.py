#!/usr/bin/env python3
"""Lista/extrai arquivos de um .rez do LithTech (formato do rezmgr, little-endian).

Uso:
  rez_extract.py ARQUIVO.REZ --list [filtro]
  rez_extract.py ARQUIVO.REZ --extract caminho/dentro.ext SAIDA
  rez_extract.py ARQUIVO.REZ --extract-all PASTA_SAIDA [filtro]
"""
import os
import struct
import sys


def read_dir(f, pos, size, prefix, out):
    f.seek(pos)
    blk = f.read(size)
    p = 0
    subdirs = []
    while p < len(blk):
        kind, = struct.unpack_from('<I', blk, p)
        p += 4
        if kind == 1:  # diretorio
            dpos, dsize, _t = struct.unpack_from('<III', blk, p)
            p += 12
            end = blk.index(b'\0', p)
            name = blk[p:end].decode('latin-1')
            p = end + 1
            subdirs.append((prefix + name + '/', dpos, dsize))
        else:  # recurso
            rpos, rsize, _t, _id, rtype, nkeys = struct.unpack_from('<IIIIII', blk, p)
            p += 24
            end = blk.index(b'\0', p)
            name = blk[p:end].decode('latin-1')
            p = end + 1
            end = blk.index(b'\0', p)  # descricao
            p = end + 1
            p += 4 * nkeys
            ext = struct.pack('<I', rtype).decode('latin-1')[::-1].strip('\0')
            out.append((prefix + name + ('.' + ext if ext else ''), rpos, rsize))
    for pre, dpos, dsize in subdirs:
        if dsize:
            read_dir(f, dpos, dsize, pre, out)


def index(path):
    f = open(path, 'rb')
    hdr = f.read(512)
    eof = hdr.index(b'\r\n\x1a') + 3  # depois do CR LF 0x1A: versao, RootDirPos, RootDirSize
    root_pos, root_size = struct.unpack_from('<II', hdr, eof + 4)
    out = []
    read_dir(f, root_pos, root_size, '', out)
    return f, out


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    f, files = index(sys.argv[1])
    cmd = sys.argv[2]
    if cmd == '--list':
        flt = sys.argv[3].lower() if len(sys.argv) > 3 else ''
        for name, pos, size in files:
            if flt in name.lower():
                print('%10d  %s' % (size, name))
    elif cmd == '--extract':
        want = sys.argv[3].lower().replace('\\', '/')
        for name, pos, size in files:
            if name.lower() == want:
                f.seek(pos)
                os.makedirs(os.path.dirname(os.path.abspath(sys.argv[4])), exist_ok=True)
                open(sys.argv[4], 'wb').write(f.read(size))
                print('ok', name, size)
                return 0
        print('nao achado:', want)
        return 2
    elif cmd == '--extract-all':
        flt = sys.argv[4].lower() if len(sys.argv) > 4 else ''
        n = 0
        for name, pos, size in files:
            if flt in name.lower():
                dest = os.path.join(sys.argv[3], name)
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                f.seek(pos)
                open(dest, 'wb').write(f.read(size))
                n += 1
        print(n, 'arquivos')
    return 0


if __name__ == '__main__':
    sys.exit(main())
