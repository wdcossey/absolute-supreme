#!/usr/bin/env python3
"""Disassemble a range of a 32-bit PE with imported-call and string annotation.

Usage: disasm.py <module> <start_va_hex> <count_insns> [--undname PATH_TO_undname.exe]
Read-only; pefile + capstone.
"""
import sys, struct, re, subprocess, pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

def main():
    path, start, n = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3])
    pe = pefile.PE(path)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    iat = {}
    for e in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', []):
        for i in e.imports:
            iat[i.address] = (i.name.decode() if i.name else 'ord%d' % i.ordinal)
    def short(name):
        m = re.match(r'\?+([0-9A-Za-z_]+)@([0-9A-Za-z_]+)@', name)
        if name.startswith('??0'): return 'ctor ' + name[3:].split('@')[0]
        if name.startswith('??1'): return 'dtor ' + name[3:].split('@')[0]
        return f'{m.group(2)}::{m.group(1)}' if m else name
    def strat(va):
        o = va - base
        if 0 <= o < len(img):
            e = img.find(b'\0', o, o + 200)
            s = img[o:e]
            if len(s) >= 4 and all(32 <= c < 127 for c in s): return s.decode()
        return None
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    code = img[start - base:start - base + n * 16]
    k = 0
    for ins in md.disasm(code, start):
        ann = ''
        for m in re.finditer(r'0x([0-9a-f]{6,8})', ins.op_str):
            v = int(m.group(1), 16)
            if v in iat: ann += ' ; ' + short(iat[v])
            else:
                s = strat(v)
                if s: ann += f' ; "{s[:60]}"'
                elif base <= v < base + len(img) - 4 and '[' in ins.op_str:
                    pv = struct.unpack_from('<I', img, v - base)[0]
                    if pv in iat: ann += ' ; ->' + short(iat[pv])
        print(f'{ins.address:08x}  {ins.mnemonic:6} {ins.op_str}{ann}')
        k += 1
        if k >= n: break

if __name__ == '__main__':
    main()
