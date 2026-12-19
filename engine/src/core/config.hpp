#pragma once
// The game's text config language. Every data file (Level_Data.txt, Object_Data.txt, matlists,
// Detail_Config.txt, ...) uses it:
//
//   key = value;                      values: 12, -0.5, 1e3, "string", word, {list, {nested}}
//   Name { key = value; ... };        a segment; names repeat (Object_Data is a list of them)
//   { ... }                           an unnamed segment (one matlist has one; the engine skips it)
//   // comment   /* comment */
//
// Keys and segment names are matched case-insensitively; unknown keys are simply ignored by the
// game, so lookups here never fail: they return the caller's default. The text is Latin-1 and is
// kept as raw bytes.
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace supreme::config {

struct ParseError : std::runtime_error {
  ParseError(const std::string& message, int line)
      : std::runtime_error("line " + std::to_string(line) + ": " + message), line(line) {}
  int line;
};

struct Value {
  enum class Kind { Int, Float, String, Word, List };

  Kind kind = Kind::Word;
  std::int64_t integer = 0;  // Int
  double real = 0.0;         // Float (Int values have it too)
  std::string text;          // String (without quotes), Word, and the source text of numbers
  std::vector<Value> list;   // List

  bool isNumber() const noexcept { return kind == Kind::Int || kind == Kind::Float; }
  bool isList() const noexcept { return kind == Kind::List; }

  double number(double fallback = 0.0) const noexcept { return isNumber() ? real : fallback; }
  // Text of a String or Word; numbers give their source text, lists give "".
  const std::string& str() const noexcept;
  // List element i as a number (a scalar counts as a one-element list).
  double at(std::size_t i, double fallback = 0.0) const noexcept;
};

struct Segment;

// One item of a segment: either `key = value` or a nested segment (`segment` set, `value` unused).
// A bare word with no '=' (some text files have them) is an entry with an empty Word value.
struct Entry {
  std::string key;
  Value value;
  std::unique_ptr<Segment> segment;

  bool isSegment() const noexcept { return segment != nullptr; }
};

struct Segment {
  std::string name;
  std::vector<Entry> entries;

  // First `key = value` with this key (case-insensitive), or nullptr.
  const Value* find(std::string_view key) const noexcept;
  bool has(std::string_view key) const noexcept { return find(key) != nullptr; }

  double number(std::string_view key, double fallback = 0.0) const noexcept;
  int integer(std::string_view key, int fallback = 0) const noexcept;
  std::string string(std::string_view key, std::string_view fallback = {}) const;

  // Nested segments, all or only those with this name (case-insensitive), in file order.
  std::vector<const Segment*> segments(std::string_view filter = {}) const;
  const Segment* segment(std::string_view wanted) const noexcept;
};

// Parses a whole file. Throws ParseError (with the line number) on malformed text.
Segment parse(std::string_view text);

}  // namespace supreme::config
