#!/usr/bin/env python3
"""Find references to a VA in a 32-bit PE: rel32 call/jmp targets and absolute dwords.

Usage: xrefs.py <module> <va_hex> [<va_hex> ...]
Read-only; pefile.
"""
import sys, struct, pefile

def main():
    pe = pefile.PE(sys.argv[1]); base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    for t in sys.argv[2:]:
        tv = int(t, 16)
        hits = []
        needle = struct.pack('<I', tv)
        i = img.find(needle)
        while i != -1:
            hits.append(f"abs@{base+i:08x}"); i = img.find(needle, i + 1)
        for s in pe.sections:
            if not s.Characteristics & 0x20000000: continue
            d = s.get_data(); va0 = base + s.VirtualAddress
            for o in range(len(d) - 5):
                if d[o] in (0xe8, 0xe9):
                    rel = struct.unpack_from('<i', d, o + 1)[0]
                    if va0 + o + 5 + rel == tv:
                        hits.append(f"{'call' if d[o]==0xe8 else 'jmp'}@{va0+o:08x}")
        print(t, ' '.join(hits) or '(none)')

if __name__ == '__main__':
    main()
