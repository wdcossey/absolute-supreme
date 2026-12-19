#!/usr/bin/env python3
"""Walk MSVC (VC6) RTTI in a 32-bit PE: classes, vtables, base classes.

Usage: rtti.py <module.dll> [--tsv out.tsv] [--filter REGEX]

For every complete-object-locator (COL) referenced from a vtable slot -1 it
prints: vtable VA, vtable size (slots until the next non-code pointer),
class name (demangled-ish: A@B -> B::A), this-offset of the subobject, and
the base class list from the class hierarchy descriptor.
Read-only; needs pefile.
"""
import sys, re, struct, pefile

def dem(n):
    # '.?AVFoo@Bar@Housemarque@@' -> 'Housemarque::Bar::Foo'
    n = n[4:] if n.startswith('.?A') else n
    n = n.rstrip('@')
    if '?$' in n or '<' in n:
        return n  # templates: leave raw
    return '::'.join(reversed([p for p in n.split('@') if p]))

class PE:
    def __init__(self, path):
        self.pe = pefile.PE(path, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.data = self.pe.get_memory_mapped_image()
        self.secs = [(self.base + s.VirtualAddress, self.base + s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData), s) for s in self.pe.sections]
    def u32(self, va):
        o = va - self.base
        if o < 0 or o + 4 > len(self.data): return None
        return struct.unpack_from('<I', self.data, o)[0]
    def cstr(self, va):
        o = va - self.base
        e = self.data.find(b'\0', o)
        return self.data[o:e].decode('latin1')
    def is_code(self, va):
        for a, b, s in self.secs:
            if a <= va < b: return bool(s.Characteristics & 0x20000000)
        return False
    def valid(self, va):
        return va is not None and any(a <= va < b for a, b, s in self.secs)

def walk(path):
    p = PE(path)
    data = p.data
    # type descriptors
    tds = {}
    for m in re.finditer(rb'\.\?A[VU][^\x00]+\x00', data):
        td = p.base + m.start() - 8
        tds[td] = m.group()[:-1].decode('latin1')
    # COLs: sig 0, offset, cdOffset, pTD, pCHD
    cols = {}
    for o in range(0, len(data) - 20, 4):
        sig, off, cd, ptd, pchd = struct.unpack_from('<IIIII', data, o)
        if sig == 0 and ptd in tds and p.valid(pchd):
            cols[p.base + o] = (off, ptd, pchd)
    # vtables: dword equal to a COL address, followed by code pointer
    out = []
    colset = set(cols)
    for o in range(0, len(data) - 8, 4):
        v = struct.unpack_from('<I', data, o)[0]
        if v in colset:
            vt = p.base + o + 4
            first = p.u32(vt)
            if first is None or not p.is_code(first): continue
            n = 0
            while True:
                f = p.u32(vt + 4 * n)
                if f is None or not p.is_code(f): break
                if n and (vt + 4 * n - 4 - p.base) in () : break
                n += 1
                if p.u32(vt + 4 * n) in colset: break
            off, ptd, pchd = cols[v]
            # hierarchy
            attrs, nb, pba = p.u32(pchd + 4), p.u32(pchd + 8), p.u32(pchd + 12)
            bases = []
            if nb and nb < 64:
                for i in range(1, nb):
                    bcd = p.u32(pba + 4 * i)
                    btd = p.u32(bcd)
                    if btd in tds: bases.append(dem(tds[btd]))
            out.append((vt, n, dem(tds[ptd]), off, bases, [p.u32(vt + 4*i) for i in range(n)]))
    return out

def main():
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(1)
    res = walk(sys.argv[1])
    flt = None
    if '--filter' in sys.argv: flt = re.compile(sys.argv[sys.argv.index('--filter') + 1])
    tsv = open(sys.argv[sys.argv.index('--tsv') + 1], 'w') if '--tsv' in sys.argv else None
    for vt, n, name, off, bases, slots in sorted(res, key=lambda r: r[2]):
        if flt and not flt.search(name): continue
        line = f"{vt:08x}\t{n}\t{name}\t+{off}\t{' < '.join(bases)}"
        print(line)
        if tsv: tsv.write(line + '\t' + ' '.join(f'{s:08x}' for s in slots) + '\n')

if __name__ == '__main__':
    main()
