#include "level/ai_paths.hpp"

#include <charconv>
#include <system_error>

#include "core/bytes.hpp"
#include "level/files.hpp"

namespace supreme::level {

AiPath decodeAiPath(std::span<const std::uint8_t> file) {
  if (file.size() % 16)
    throw FormatError("AI path size " + std::to_string(file.size()) + " is not a multiple of 16");
  ByteReader r(file);
  AiPath p;
  p.waypoints.reserve(file.size() / 16);
  while (!r.atEnd()) {
    AiWaypoint w;
    w.kind = r.u32();
    w.x = r.f32();
    w.z = r.f32();
    w.param = r.f32();
    p.waypoints.push_back(w);
  }
  return p;
}

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

template <typename T>
bool parseField(std::string_view s, T& out) {
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc() && end == s.data() + s.size();
}

}  // namespace

std::vector<AiSummaryRow> parseAiSummary(std::string_view text) {
  std::vector<AiSummaryRow> rows;
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t eol = text.find('\n', pos);
    if (eol == std::string_view::npos) eol = text.size();
    const std::string_view line = text.substr(pos, eol - pos);
    pos = eol + 1;
    std::string_view fields[3];
    int n = 0;
    for (std::size_t i = 0; i < line.size() && n < 3;) {
      while (i < line.size() && isSpace(line[i])) ++i;
      const std::size_t start = i;
      while (i < line.size() && !isSpace(line[i])) ++i;
      if (i > start) fields[n++] = line.substr(start, i - start);
    }
    AiSummaryRow row;
    if (n == 3 && parseField(fields[0], row.index) && parseField(fields[1], row.time) && parseField(fields[2], row.runs))
      rows.push_back(row);
  }
  return rows;
}

AiPaths loadAiPaths(const GameFs& fs, const std::string& dir) {
  AiPaths out;
  for (int n = 0;; ++n) {
    const std::string path = dir + "/AI_Path_" + std::to_string(n) + ".dat";
    auto bytes = fs.readBytes(path);
    if (!bytes) break;
    out.paths.push_back(withPath(path, [&] { return decodeAiPath(*bytes); }));
  }
  if (auto text = fs.readText(dir + "/Summary.lst")) out.summary = parseAiSummary(*text);
  return out;
}

}  // namespace supreme::level
