#!/usr/bin/env python3
"""Survey every PE module in a Supreme Snowboarding install.

Usage: pe_survey.py <GAME_DIR> [--json out.json] [--imports]

Prints per module: size, timestamp, version-info strings, import DLLs (with
function counts), export count and RTTI class count. With --json writes the
full data (all import names, export names, RTTI names) for later scripts.
Read-only; needs pefile.
"""
import sys, os, json, re, datetime
import pefile

def rtti_names(data):
    out = set()
    for m in re.finditer(rb'\.\?A[VU]([A-Za-z0-9_@?$]+?)@@\x00', data):
        out.add(m.group(1).decode('latin1'))
    return sorted(out)

def demangle_simple(n):
    # 'Foo@Bar' -> 'Bar::Foo' (nested), good enough for overview
    parts = [p for p in n.split('@') if p]
    return '::'.join(reversed(parts))

def survey(path):
    pe = pefile.PE(path, fast_load=True)
    pe.parse_data_directories(directories=[
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT'],
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXPORT'],
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_RESOURCE']])
    d = {'file': os.path.basename(path), 'size': os.path.getsize(path),
         'timestamp': datetime.datetime.fromtimestamp(pe.FILE_HEADER.TimeDateStamp, datetime.timezone.utc).strftime('%Y-%m-%d'),
         'imagebase': hex(pe.OPTIONAL_HEADER.ImageBase),
         'linker': f"{pe.OPTIONAL_HEADER.MajorLinkerVersion}.{pe.OPTIONAL_HEADER.MinorLinkerVersion}",
         'imports': {}, 'exports': [], 'version': {}}
    for e in getattr(pe, 'DIRECTORY_ENTRY_IMPORT', []):
        names = []
        for i in e.imports:
            names.append(i.name.decode('latin1') if i.name else f'ord{i.ordinal}')
        d['imports'].setdefault(e.dll.decode('latin1').lower(), []).extend(names)
    if hasattr(pe, 'DIRECTORY_ENTRY_EXPORT'):
        for s in pe.DIRECTORY_ENTRY_EXPORT.symbols:
            d['exports'].append(s.name.decode('latin1') if s.name else f'ord{s.ordinal}')
    try:
        for fi in getattr(pe, 'FileInfo', []) or []:
            for f in fi:
                for st in getattr(f, 'StringTable', []):
                    for k, v in st.entries.items():
                        d['version'][k.decode('latin1')] = v.decode('latin1')
    except Exception:
        pass
    data = open(path, 'rb').read()
    d['rtti'] = rtti_names(data)
    return d

def main():
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(1)
    gd = sys.argv[1]
    mods = sorted(f for f in os.listdir(gd) if f.lower().endswith(('.dll', '.exe', '.asi')))
    res = []
    for m in mods:
        try:
            res.append(survey(os.path.join(gd, m)))
        except Exception as ex:
            print(m, 'ERR', ex)
    for d in res:
        imps = ', '.join(f"{k}({len(v)})" for k, v in d['imports'].items())
        print(f"{d['file']:28} {d['size']:>8} {d['timestamp']} lk{d['linker']} base={d['imagebase']} exp={len(d['exports'])} rtti={len(d['rtti'])}")
        print(f"    imports: {imps}")
        if d['version']:
            print('    version:', {k: v for k, v in d['version'].items() if k in ('CompanyName','FileDescription','FileVersion','LegalCopyright','ProductName')})
    if '--json' in sys.argv:
        out = sys.argv[sys.argv.index('--json') + 1]
        json.dump(res, open(out, 'w'), indent=1)

if __name__ == '__main__':
    main()
