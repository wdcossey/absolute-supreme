"""Case-insensitive path resolution against the player's game folder.

The game stores paths like "data/levels/village/tracks/easy/village_easy.bin" in mixed case
and relies on Windows' case-insensitive file system. This resolves them on any OS.
"""
import os

BACKSLASH = chr(92)


class GameFS:
    def __init__(self, root):
        self.root = os.path.abspath(root)
        self._cache = {}

    def _listdir(self, d):
        r = self._cache.get(d)
        if r is None:
            try:
                r = {n.lower(): n for n in os.listdir(d)}
            except OSError:
                r = {}
            self._cache[d] = r
        return r

    def resolve(self, rel):
        """Return the real absolute path for a game-relative path, or None if missing."""
        if rel is None:
            return None
        rel = rel.replace(BACKSLASH, '/').strip()
        if not rel:
            return None
        cur = self.root
        for part in [p for p in rel.split('/') if p and p != '.']:
            real = self._listdir(cur).get(part.lower())
            if real is None:
                return None
            cur = os.path.join(cur, real)
        return cur

    def exists(self, rel):
        return self.resolve(rel) is not None

    def rel(self, abspath):
        return os.path.relpath(abspath, self.root).replace(BACKSLASH, '/')
