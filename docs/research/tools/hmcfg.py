"""Parser for Housemarque's text config format (Level_Data.txt, Resource_Config.txt,
Object_Data.txt, Land_Materials.txt, Object_Classes.txt, ...).

Grammar (as observed in the shipped data):
    file    := item*
    item    := IDENT '=' value ';'
             | IDENT '{' item* '}' ';'?        (a named segment; names repeat)
    value   := NUMBER | STRING | IDENT | '{' [value (',' value)*] '}'
Comments: '//' to end of line and '/* */' are skipped (defensive; rarely used).
Keys are case-sensitive in the files but the engine matches them via CPP_Identifier;
we keep them as written and offer case-insensitive lookup helpers.
"""
import re

_TOK = re.compile(r'''
    (?P<ws>\s+|//[^\n]*|/\*.*?\*/|\#[^\n]*) |
    (?P<str>"[^"\n]*") |
    (?P<num>[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?) |
    (?P<id>[A-Za-z_][A-Za-z_0-9.\-]*) |
    (?P<p>[{}=;,])
''', re.S | re.X)


class ParseError(Exception):
    pass


def tokenize(text):
    pos, n = 0, len(text)
    out = []
    while pos < n:
        m = _TOK.match(text, pos)
        if not m:
            raise ParseError(f"bad char {text[pos]!r} at offset {pos}")
        pos = m.end()
        k = m.lastgroup
        if k == 'ws':
            continue
        v = m.group(k)
        if k == 'str':
            v = v[1:-1]
        elif k == 'num':
            v = float(v) if any(c in v for c in '.eE') else int(v)
        out.append((k, v))
    return out


class Segment:
    """A named block: .name, .items (ordered list of (key, value) or Segment)."""
    __slots__ = ('name', 'items')

    def __init__(self, name):
        self.name = name
        self.items = []

    def keys(self):
        return [k for k, _ in self.pairs()]

    def pairs(self):
        return [it for it in self.items if not isinstance(it, Segment)]

    def segments(self, name=None):
        return [it for it in self.items if isinstance(it, Segment)
                and (name is None or it.name.lower() == name.lower())]

    def get(self, key, default=None):
        kl = key.lower()
        for it in self.items:
            if not isinstance(it, Segment) and it[0].lower() == kl:
                return it[1]
        return default

    def as_dict(self):
        return {k: v for k, v in self.pairs()}

    def __repr__(self):
        return f"Segment({self.name!r}, {len(self.items)} items)"


def _value(toks, i):
    k, v = toks[i]
    if (k, v) == ('p', '{'):
        lst = []
        i += 1
        if toks[i] == ('p', '}'):
            return lst, i + 1
        while True:
            val, i = _value(toks, i)
            lst.append(val)
            if toks[i] == ('p', ','):
                i += 1
                if toks[i] == ('p', '}'):   # trailing comma
                    return lst, i + 1
                continue
            if toks[i] == ('p', '}'):
                return lst, i + 1
            raise ParseError(f"expected , or }} in list, got {toks[i]}")
    if k in ('num', 'str', 'id'):
        return v, i + 1
    raise ParseError(f"unexpected token {toks[i]}")


def _items(toks, i, seg, top):
    while i < len(toks):
        k, v = toks[i]
        if (k, v) == ('p', '}'):
            if top:
                raise ParseError("unbalanced }")
            i += 1
            if i < len(toks) and toks[i] == ('p', ';'):
                i += 1
            return i
        if (k, v) == ('p', ';'):
            i += 1
            continue
        if k != 'id':
            raise ParseError(f"expected identifier, got {toks[i]} (token {i})")
        nk, nv = toks[i + 1]
        if (nk, nv) == ('p', '='):
            val, i = _value(toks, i + 2)
            seg.items.append((v, val))
            if i < len(toks) and toks[i] == ('p', ';'):
                i += 1
        elif (nk, nv) == ('p', '{'):
            sub = Segment(v)
            i = _items(toks, i + 2, sub, False)
            seg.items.append(sub)
        else:
            raise ParseError(f"expected = or {{ after {v!r}, got {toks[i + 1]}")
    if not top:
        raise ParseError("unexpected end of file inside a segment")
    return i


def parse_text(text):
    root = Segment('<root>')
    _items(tokenize(text), 0, root, True)
    return root


def parse_file(path):
    with open(path, 'r', encoding='latin-1') as f:
        return parse_text(f.read())
