#!/usr/bin/env python3
"""Print ASCII strings of a PE file with their virtual addresses.

Usage: pestrings.py <file> [regex] [-n MINLEN]
Output: VA<TAB>string. Read-only; needs pefile.
"""
import sys, re, pefile

def main():
    path = sys.argv[1]
    pat = None; minlen = 4
    args = sys.argv[2:]
    if '-n' in args:
        i = args.index('-n'); minlen = int(args[i+1]); del args[i:i+2]
    if args: pat = re.compile(args[0], re.I)
    pe = pefile.PE(path, fast_load=True)
    data = pe.__data__
    for m in re.finditer(rb'[\x20-\x7e\t]{%d,}' % minlen, data):
        s = m.group().decode('latin1')
        if pat and not pat.search(s): continue
        try:
            va = pe.OPTIONAL_HEADER.ImageBase + pe.get_rva_from_offset(m.start())
            print(f"{va:08x}\t{s}")
        except Exception:
            print(f"????????\t{s}")

if __name__ == '__main__':
    main()
