// mergeConfig: applies key overrides (plain and block-scoped) to the game's config text.
// Kept apart from the CreateFile hooks so the unit tests can link it on its own.
// The syntax and semantics are documented in file_redirect.hpp.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>
#include <sstream>

#include "file_redirect.hpp"

namespace supreme::files {
namespace {

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string trim(const std::string& s) {
  const auto b = s.find_first_not_of(" \t");
  const auto e = s.find_last_not_of(" \t");
  return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}

std::string leadingSpace(const std::string& s) {
  return s.substr(0, std::min(s.find_first_not_of(" \t"), s.size()));
}

bool iequals(const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }

// The line without a trailing "//" comment (a "//" inside quotes is kept).
std::string stripComment(const std::string& s) {
  bool quoted = false;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '"') {
      quoted = !quoted;
    } else if (!quoted && s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') {
      return s.substr(0, i);
    }
  }
  return s;
}

// Opening minus closing braces, ignoring those inside quotes.
int braceBalance(const std::string& s) {
  int depth = 0;
  bool quoted = false;
  for (char c : s) {
    if (c == '"') quoted = !quoted;
    if (quoted) continue;
    if (c == '{') ++depth;
    if (c == '}') --depth;
  }
  return depth;
}

struct Frame {
  std::string name;
  std::set<std::string> keys;  // lower case: keys that stand directly in this block
  std::string indent;          // indentation of its first key line
  bool hasKeys = false;
};

struct Scoped {
  std::vector<std::string> blocks;
  std::string key;
  std::string value;
  std::string name;  // as given, for `unmatched`
  bool matched = false;
};

// True if `blocks` names the innermost end of the nesting, e.g. {"Outer", "Inner"} matches
// the stack [..., Outer, Inner].
bool pathMatches(const std::vector<std::string>& blocks, const std::vector<Frame>& stack) {
  if (blocks.size() > stack.size()) return false;
  const size_t offset = stack.size() - blocks.size();
  for (size_t i = 0; i < blocks.size(); ++i) {
    if (!iequals(blocks[i], stack[offset + i].name)) return false;
  }
  return true;
}

}  // namespace

ScopedKey parseScopedKey(const std::string& name) {
  ScopedKey out;
  size_t start = 0;
  for (size_t dot; (dot = name.find('.', start)) != std::string::npos; start = dot + 1) {
    out.blocks.push_back(name.substr(start, dot - start));
  }
  out.key = name.substr(start);
  out.valid = !out.key.empty() &&
              std::none_of(out.blocks.begin(), out.blocks.end(), [](const std::string& b) { return b.empty(); });
  return out;
}

std::string mergeConfig(const std::string& original, const FileOverride& override,
                        std::vector<std::string>* unmatched) {
  if (override.replaceWhole) return override.content;

  std::vector<Scoped> scoped;
  for (const auto& [name, value] : override.keys) {
    if (name.find('.') == std::string::npos) continue;  // plain key
    ScopedKey s = parseScopedKey(name);
    if (!s.valid) {
      if (unmatched) unmatched->push_back(name);
      continue;
    }
    scoped.push_back({std::move(s.blocks), std::move(s.key), value, name});
  }
  // Most specific first: the first match on a line wins.
  std::stable_sort(scoped.begin(), scoped.end(),
                   [](const Scoped& a, const Scoped& b) { return a.blocks.size() > b.blocks.size(); });

  std::set<std::string> done;  // plain keys found (lower case)
  std::vector<Frame> stack;    // enclosing blocks, outermost first
  std::string pendingHeader;   // a bare name on its own line: the header if "{" follows
  int valueDepth = 0;          // > 0 inside a value that spans lines: `key = {` ... `};`
  std::string out;
  std::istringstream in(original);
  std::string line;
  while (std::getline(in, line)) {
    const bool cr = !line.empty() && line.back() == '\r';
    if (cr) line.pop_back();
    const char* eol = cr ? "\r\n" : "\n";
    const std::string code = stripComment(line);
    const std::string rawLine = line;
    std::string before;  // lines inserted ahead of this one
    bool replaced = false;

    if (valueDepth > 0) {
      valueDepth = std::max(0, valueDepth + braceBalance(code));
    } else {
      const auto eq = code.find('=');
      const std::string lhs = eq == std::string::npos ? std::string() : code.substr(0, eq);
      if (eq != std::string::npos && lhs.find_first_of("{}") == std::string::npos && !trim(lhs).empty()) {
        // A `key = value;` line.
        const std::string key = trim(lhs);
        pendingHeader.clear();
        const int balance = braceBalance(code.substr(eq + 1));
        valueDepth = std::max(0, balance);
        if (!stack.empty()) {
          Frame& frame = stack.back();
          frame.keys.insert(lower(key));
          if (!frame.hasKeys) frame.indent = leadingSpace(line), frame.hasKeys = true;
        }
        for (Scoped& s : scoped) {
          if (!iequals(s.key, key) || !pathMatches(s.blocks, stack)) continue;
          if (!replaced) line = leadingSpace(line) + key + "\t= " + s.value + ";";
          s.matched = replaced = true;  // a less specific match counts as found too
        }
        // `key = value; };` closes the block on the same line (not seen in the stock files).
        for (int i = balance; i < 0 && !stack.empty(); ++i) stack.pop_back();
      } else {
        // Structure: block headers, "{" and "}" (several may share a line).
        const std::string trimmed = trim(code);
        bool first = true;
        bool quoted = false;
        size_t segment = 0;
        for (size_t i = 0; i < code.size(); ++i) {
          const char c = code[i];
          if (c == '"') quoted = !quoted;
          if (quoted) continue;
          if (c == '{') {
            std::string name = trim(code.substr(segment, i - segment));
            if (name.empty()) name = pendingHeader;
            pendingHeader.clear();
            stack.push_back({name, {}, {}, false});
            segment = i + 1;
            first = false;
          } else if (c == '}') {
            if (!stack.empty()) {
              // Insert missing block-scoped keys, but only before a "}" that starts its line.
              if (first && trimmed.front() == '}') {
                Frame& frame = stack.back();
                const std::string indent = frame.hasKeys ? frame.indent : leadingSpace(line) + "\t";
                for (Scoped& s : scoped) {
                  if (frame.keys.count(lower(s.key)) || !pathMatches(s.blocks, stack)) continue;
                  before += indent + s.key + "\t= " + s.value + ";" + eol;
                  frame.keys.insert(lower(s.key));
                  s.matched = true;
                }
              }
              stack.pop_back();
            }
            pendingHeader.clear();
            segment = i + 1;
            first = false;
          } else if (c == ';') {
            segment = i + 1;
          }
        }
        if (first && !trimmed.empty()) {
          pendingHeader = trimmed.find_first_of("=;\",") == std::string::npos ? trimmed : std::string();
        }
      }
    }

    // Plain keys: exactly the original rule (any line with "=" whose left side is the key),
    // unless a block-scoped override already rewrote the line.
    if (const auto eq = rawLine.find('='); eq != std::string::npos) {
      const std::string key = trim(rawLine.substr(0, eq));
      for (const auto& [k, v] : override.keys) {
        if (_stricmp(k.c_str(), key.c_str()) == 0) {
          if (!replaced) line = key + "\t= " + v + ";";
          done.insert(lower(k));
          break;
        }
      }
    }
    out += before + line + eol;
  }
  for (const auto& [k, v] : override.keys) {
    if (k.find('.') == std::string::npos && !done.count(lower(k))) out += k + "\t= " + v + ";\r\n";
  }
  for (const Scoped& s : scoped) {
    if (!s.matched && unmatched) unmatched->push_back(s.name);
  }
  return out;
}

}  // namespace supreme::files
