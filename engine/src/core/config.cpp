#include "core/config.hpp"

#include <charconv>
#include <cstdlib>

#include "core/strings.hpp"

namespace supreme::config {

namespace {

enum class Tok { Word, String, LBrace, RBrace, Equals, Semicolon, Comma, End };

struct Token {
  Tok type = Tok::End;
  std::string_view text;
  int line = 1;
};

bool isDelimiter(char c) {
  return c == '{' || c == '}' || c == '=' || c == ';' || c == ',' || c == '"' || c == ' ' || c == '\t' ||
         c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

class Lexer {
 public:
  explicit Lexer(std::string_view text) : s_(text) {}

  Token next() {
    skipSpaceAndComments();
    Token t;
    t.line = line_;
    if (pos_ >= s_.size()) return t;
    const char c = s_[pos_];
    auto single = [&](Tok type) {
      t.type = type;
      t.text = s_.substr(pos_++, 1);
      return t;
    };
    switch (c) {
      case '{': return single(Tok::LBrace);
      case '}': return single(Tok::RBrace);
      case '=': return single(Tok::Equals);
      case ';': return single(Tok::Semicolon);
      case ',': return single(Tok::Comma);
      case '"': {
        const std::size_t start = ++pos_;
        while (pos_ < s_.size() && s_[pos_] != '"' && s_[pos_] != '\n') ++pos_;
        if (pos_ >= s_.size() || s_[pos_] != '"') throw ParseError("unterminated string", t.line);
        t.type = Tok::String;
        t.text = s_.substr(start, pos_ - start);
        ++pos_;
        return t;
      }
      default: {
        const std::size_t start = pos_;
        while (pos_ < s_.size() && !isDelimiter(s_[pos_]) && !startsComment()) ++pos_;
        t.type = Tok::Word;
        t.text = s_.substr(start, pos_ - start);
        return t;
      }
    }
  }

 private:
  bool startsComment() const {
    return pos_ + 1 < s_.size() && s_[pos_] == '/' && (s_[pos_ + 1] == '/' || s_[pos_ + 1] == '*');
  }

  void skipSpaceAndComments() {
    while (pos_ < s_.size()) {
      const char c = s_[pos_];
      if (c == '\n') {
        ++line_;
        ++pos_;
      } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
        ++pos_;
      } else if (startsComment() && s_[pos_ + 1] == '/') {
        while (pos_ < s_.size() && s_[pos_] != '\n') ++pos_;
      } else if (startsComment()) {
        const int startLine = line_;
        pos_ += 2;
        while (pos_ + 1 < s_.size() && !(s_[pos_] == '*' && s_[pos_ + 1] == '/')) {
          if (s_[pos_] == '\n') ++line_;
          ++pos_;
        }
        if (pos_ + 1 >= s_.size()) throw ParseError("unterminated /* comment", startLine);
        pos_ += 2;
      } else {
        return;
      }
    }
  }

  std::string_view s_;
  std::size_t pos_ = 0;
  int line_ = 1;
};

// A word that is entirely a number becomes Int (no '.', 'e' or 'E') or Float.
Value wordValue(std::string_view word) {
  Value v;
  v.text = std::string(word);
  v.kind = Value::Kind::Word;
  if (word.empty()) return v;
  std::string_view digits = word;
  if (digits.front() == '+') digits.remove_prefix(1);  // from_chars does not accept a leading '+'
  if (digits.empty()) return v;
  const bool looksFloat = digits.find_first_of(".eE") != std::string_view::npos;
  const char* first = digits.data();
  const char* last = digits.data() + digits.size();
  if (!looksFloat) {
    std::int64_t i = 0;
    auto [ptr, ec] = std::from_chars(first, last, i);
    if (ec == std::errc() && ptr == last) {
      v.kind = Value::Kind::Int;
      v.integer = i;
      v.real = static_cast<double>(i);
    }
    return v;
  }
  double d = 0.0;
  auto [ptr, ec] = std::from_chars(first, last, d);
  if (ec == std::errc() && ptr == last) {
    v.kind = Value::Kind::Float;
    v.real = d;
    v.integer = static_cast<std::int64_t>(d);
  }
  return v;
}

class Parser {
 public:
  explicit Parser(std::string_view text) : lex_(text) { advance(); }

  Segment parseFile() {
    Segment root;
    root.name = "<root>";
    parseItems(root, true);
    return root;
  }

 private:
  void advance() { cur_ = lex_.next(); }
  [[noreturn]] void fail(const std::string& message) const { throw ParseError(message, cur_.line); }

  Value parseValue() {
    if (cur_.type == Tok::LBrace) {
      Value list;
      list.kind = Value::Kind::List;
      advance();
      while (cur_.type != Tok::RBrace) {
        if (cur_.type == Tok::End) fail("missing } in list");
        if (cur_.type == Tok::Comma) {  // tolerate empty elements and trailing commas
          advance();
          continue;
        }
        list.list.push_back(parseValue());
      }
      advance();
      return list;
    }
    if (cur_.type == Tok::String) {
      Value v;
      v.kind = Value::Kind::String;
      v.text = std::string(cur_.text);
      advance();
      return v;
    }
    if (cur_.type == Tok::Word) {
      Value v = wordValue(cur_.text);
      advance();
      return v;
    }
    fail("expected a value, got '" + std::string(cur_.text) + "'");
  }

  void parseItems(Segment& seg, bool top) {
    while (true) {
      switch (cur_.type) {
        case Tok::End:
          if (!top) fail("missing } at end of file (segment '" + seg.name + "')");
          return;
        case Tok::RBrace:
          if (top) fail("unbalanced }");
          advance();
          return;
        case Tok::Semicolon:
        case Tok::Comma:
          advance();
          continue;
        case Tok::LBrace: {  // unnamed segment
          advance();
          Entry e;
          e.segment = std::make_unique<Segment>();
          parseItems(*e.segment, false);
          seg.entries.push_back(std::move(e));
          continue;
        }
        case Tok::Word:
        case Tok::String: {
          Entry e;
          e.key = std::string(cur_.text);
          advance();
          if (cur_.type == Tok::Equals) {
            advance();
            e.value = parseValue();
          } else if (cur_.type == Tok::LBrace) {
            advance();
            e.segment = std::make_unique<Segment>();
            e.segment->name = e.key;
            parseItems(*e.segment, false);
          }  // else: a bare word, kept with an empty Word value
          seg.entries.push_back(std::move(e));
          continue;
        }
        case Tok::Equals:
          fail("'=' without a key");
      }
    }
  }

  Lexer lex_;
  Token cur_;
};

const std::string kEmpty;

}  // namespace

const std::string& Value::str() const noexcept { return kind == Kind::List ? kEmpty : text; }

double Value::at(std::size_t i, double fallback) const noexcept {
  if (kind != Kind::List) return i == 0 ? number(fallback) : fallback;
  return i < list.size() ? list[i].number(fallback) : fallback;
}

const Value* Segment::find(std::string_view key) const noexcept {
  for (const Entry& e : entries)
    if (!e.isSegment() && equalsIgnoreCase(e.key, key)) return &e.value;
  return nullptr;
}

double Segment::number(std::string_view key, double fallback) const noexcept {
  const Value* v = find(key);
  return v ? v->number(fallback) : fallback;
}

int Segment::integer(std::string_view key, int fallback) const noexcept {
  const Value* v = find(key);
  return v && v->isNumber() ? static_cast<int>(v->integer) : fallback;
}

std::string Segment::string(std::string_view key, std::string_view fallback) const {
  const Value* v = find(key);
  return v && !v->isList() ? v->text : std::string(fallback);
}

std::vector<const Segment*> Segment::segments(std::string_view filter) const {
  std::vector<const Segment*> out;
  for (const Entry& e : entries)
    if (e.isSegment() && (filter.empty() || equalsIgnoreCase(e.segment->name, filter))) out.push_back(e.segment.get());
  return out;
}

const Segment* Segment::segment(std::string_view wanted) const noexcept {
  for (const Entry& e : entries)
    if (e.isSegment() && equalsIgnoreCase(e.segment->name, wanted)) return e.segment.get();
  return nullptr;
}

Segment parse(std::string_view text) { return Parser(text).parseFile(); }

}  // namespace supreme::config
