#pragma once
#include <map>
#include <string>
#include <vector>

#include "cmdline.hpp"

namespace supreme::files {

// Redirects the game's opens of overridden config files to merged copies in
// %TEMP%\SupremeAsi\<pid>\ (original file + command-line overrides). The files in
// the game folder are never modified; writes to an overridden file go to the copy.
// Does nothing if there are no file overrides.
// If `musicRedirect` is set, the game's drive-by-drive search for race music
// ("<drive>:\\games/supreme/data/music/check.adp", see Main_Menu.dll) is answered on the
// first probe with the track from the game's own Data\\MUSIC folder.
// Installs nothing if there are no overrides and no music redirect.
void install(const std::wstring& gameDir, const std::map<RelativePath, FileOverride>& overrides,
             bool musicRedirect);

// An override name split at its dots: "Tolppa_Mesh.trimesh_file" -> blocks {"Tolppa_Mesh"},
// key "trimesh_file". A plain key has no blocks. `valid` is false for an empty key or block
// name ("", "Block.", ".key", "A..key").
struct ScopedKey {
  std::vector<std::string> blocks;  // outermost first
  std::string key;
  bool valid = false;
};
ScopedKey parseScopedKey(const std::string& name);

// Applies key overrides to the game's config text and returns the merged text
// (src/config_merge.cpp; unit-tested in tests/tests.cpp).
//
// The files hold `key = value;` lines grouped in named blocks, which may nest. The header
// may stand on the line before the "{":
//
//   Tolppa_Mesh {                                material
//   trimesh_file = "data/.../tricnf.txt";        {
//   };                                           texture = "...";
//                                                };
//
// Override names (the keys of FileOverride::keys) are case-insensitive:
//  - "key" (plain): replaces every `key = ...;` line anywhere in the file, whatever block it
//    is in. If the file has no such line, `key\t= value;` is appended at the end of the file.
//  - "Block.key" (block-scoped): replaces `key` only where it sits directly in a block whose
//    header is `Block {`, e.g. "Tolppa_Mesh.trimesh_file". With nested blocks the name is
//    matched against the innermost enclosing block; more names pin down its parents:
//    "Outer.Inner.key" needs `Inner` directly inside `Outer` (the path is matched from the
//    innermost block outwards, so it need not start at the top level). Repeated blocks with
//    the same name (e.g. every `in_game_camera { ... }`) are all changed. A matching block
//    that lacks the key gets `key\t= value;` inserted before its closing "};". If no block
//    matches, nothing is written and the name is added to `unmatched` (the redirect logs it).
//  - When several overrides match one line, the most specific wins: a longer block path beats
//    a shorter one, and any block-scoped name beats the plain key.
// Line endings (CRLF / LF) are kept; a block-scoped replacement keeps the line's indentation.
// Not supported: anonymous blocks (a "{" with no name), keys inside one-line blocks such as
// `frame { general { weight = 1.0; }; };`, and values that span several lines (such as
// `control_points = { ... };`). Braces inside quotes and after "//" are ignored.
std::string mergeConfig(const std::string& original, const FileOverride& override,
                        std::vector<std::string>* unmatched = nullptr);

// After install(): changes one key of a file that already has overrides, for the reads that follow.
void setKey(const RelativePath& file, const std::string& key, const std::string& value);

}  // namespace supreme::files
