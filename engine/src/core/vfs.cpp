#include "core/vfs.hpp"

#include <fstream>
#include <system_error>

#include "core/strings.hpp"

namespace supreme {

namespace fs = std::filesystem;

GameFs::GameFs(fs::path root) : root_(std::move(root)) {}

const GameFs::Listing& GameFs::listing(const fs::path& dir) const {
  auto it = cache_.find(dir);
  if (it != cache_.end()) return it->second;
  Listing names;
  std::error_code ec;
  for (fs::directory_iterator entries(dir, ec), end; !ec && entries != end; entries.increment(ec)) {
    const std::string name = entries->path().filename().string();
    names.emplace(toLowerAscii(name), name);  // keeps the first if two names differ only in case
  }
  return cache_.emplace(dir, std::move(names)).first->second;
}

std::optional<fs::path> GameFs::resolve(std::string_view relative) const {
  fs::path current = root_;
  bool any = false;
  std::size_t pos = 0;
  while (pos <= relative.size()) {
    std::size_t end = relative.find_first_of("/\\", pos);
    if (end == std::string_view::npos) end = relative.size();
    std::string_view part = relative.substr(pos, end - pos);
    pos = end + 1;
    // Trim spaces the configs sometimes leave around paths.
    while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
    while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
    if (part.empty() || part == ".") continue;
    if (part == "..") return std::nullopt;
    const Listing& names = listing(current);
    auto it = names.find(toLowerAscii(part));
    if (it == names.end()) return std::nullopt;
    current /= it->second;
    any = true;
  }
  if (!any) return std::nullopt;
  return current;
}

std::optional<std::vector<std::uint8_t>> readFileBytes(const fs::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) return std::nullopt;
  const std::streamoff size = in.tellg();
  if (size < 0) return std::nullopt;
  std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
  in.seekg(0);
  if (size > 0 && !in.read(reinterpret_cast<char*>(data.data()), size)) return std::nullopt;
  return data;
}

std::optional<std::vector<std::uint8_t>> GameFs::readBytes(std::string_view relative) const {
  auto path = resolve(relative);
  if (!path) return std::nullopt;
  return readFileBytes(*path);
}

std::optional<std::string> GameFs::readText(std::string_view relative) const {
  auto bytes = readBytes(relative);
  if (!bytes) return std::nullopt;
  return std::string(bytes->begin(), bytes->end());
}

std::vector<std::string> GameFs::list(std::string_view relativeDir) const {
  std::vector<std::string> out;
  fs::path dir = root_;
  if (!relativeDir.empty()) {
    auto resolved = resolve(relativeDir);
    if (!resolved) return out;
    dir = *resolved;
  }
  for (const auto& [lower, real] : listing(dir)) out.push_back(real);
  return out;
}

std::string GameFs::join(std::string_view a, std::string_view b) {
  if (a.empty()) return std::string(b);
  if (b.empty()) return std::string(a);
  std::string out(a);
  if (out.back() != '/' && out.back() != '\\') out += '/';
  out += b;
  return out;
}

}  // namespace supreme
