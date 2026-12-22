#!/usr/bin/env python3
"""Find call sites of imported functions in a 32-bit PE (call [IAT] / jmp [IAT] / mov reg,[IAT]).

Usage: iat_xrefs.py <module> <regex on DLL!name (mangled)> [--func]
With --func also prints the enclosing function start (nearest preceding
'push ebp; mov ebp,esp' / int3-padding heuristic). Read-only; pefile+capstone.
"""
import sys, re, struct, pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

def main():
    path, pat = sys.argv[1], re.compile(sys.argv[2])
    pe = pefile.PE(path)
    base = pe.OPTIONAL_HEADER.ImageBase
    iat = {}
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        for i in e.imports:
            n = f"{e.dll.decode().lower()}!{i.name.decode() if i.name else 'ord%d' % i.ordinal}"
            if pat.search(n): iat[i.address] = n
    text = [s for s in pe.sections if s.Characteristics & 0x20000000]
    for s in text:
        code = s.get_data(); va0 = base + s.VirtualAddress
        # byte scan for absolute references to IAT slots
        for slot, name in iat.items():
            needle = struct.pack('<I', slot)
            for m in re.finditer(re.escape(needle), code):
                off = m.start()
                print(f"{va0+off-2:08x}\t{name}")

if __name__ == '__main__':
    main()
