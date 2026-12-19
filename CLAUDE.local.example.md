# Local settings (copy to CLAUDE.local.md; that file is git-ignored)

Claude Code loads `CLAUDE.local.md` automatically. Keep every machine-specific or personal detail here,
never in tracked files.

## Owner
- Name / handle:
- Hardware (GPU, display, controller):

## Locations
| Name | Path |
|---|---|
| Repo | |
| dxwrapper clone (built) | |
| `<GAME_DIR>` play copy of the game | |
| `<REFERENCE_DIR>` stock 1.035 install (read-only) | |
| `<ADDON_DIR>` community add-on, unpacked (reference only) | |
| CD image drive (when mounted) | |
| Ghidra MCP address | |

Configure: `cmake -S . -B build -G "Visual Studio 18 2026" -A Win32 -DSUPREME_GAME_DIR="<GAME_DIR>"`
