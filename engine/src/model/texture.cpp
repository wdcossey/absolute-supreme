#include "model/texture.hpp"

#include "core/strings.hpp"
#include "core/vfs.hpp"

namespace supreme::model {

TextureResolver::TextureResolver(const GameFs& fs, std::string_view resolution, std::string_view type)
    : fs_(fs), entries_(searchEntries(resolution, type)) {}

std::vector<std::string> TextureResolver::searchEntries(std::string_view resolution, std::string_view type) {
  std::string res = "medres";
  if (equalsIgnoreCase(resolution, "Low"))
    res = "vlores";
  else if (equalsIgnoreCase(resolution, "Normal"))
    res = "lores";
  else if (equalsIgnoreCase(resolution, "High"))
    res = "medres";
  else if (equalsIgnoreCase(resolution, "Very high"))
    res = "hires";

  std::vector<std::string> out;
  if (equalsIgnoreCase(type, "24 Bit")) {
    out = {res + "/24bit/", ""};
    if (equalsIgnoreCase(resolution, "Low")) out.push_back("lores/24bit/");
  } else if (equalsIgnoreCase(type, "Compressed")) {
    out = {res + "/compressed/", ""};
  } else {
    out = {res + "/256/", "", res + "/24bit/", "medres/256/"};
  }
  for (const char* tail : {"medres/24bit/", "lores/24bit/", "hires/24bit/", "vlores/24bit/", "medres/256/",
                           "lores/256/", "hires/256/", "vlores/256/"})
    out.emplace_back(tail);
  return out;
}

std::optional<TextureResolver::Resolved> TextureResolver::resolve(std::string_view configuredPath) const {
  std::string path(configuredPath);
  for (char& c : path)
    if (c == '\\') c = '/';
  const std::size_t slash = path.rfind('/');
  const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
  const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  if (name.empty()) return std::nullopt;
  for (const std::string& entry : entries_) {
    std::string file = name;
    if (entry.ends_with("256/") && endsWithIgnoreCase(file, ".jpg")) file = file.substr(0, file.size() - 4) + ".TGA";
    std::string candidate = folder + entry + file;
    if (auto real = fs_.resolve(candidate)) return Resolved{std::move(*real), std::move(candidate), entry};
  }
  return std::nullopt;
}

std::optional<Image> TextureResolver::load(std::string_view configuredPath, std::string* error) const {
  auto found = resolve(configuredPath);
  if (!found) {
    if (error) *error = "texture not found: " + std::string(configuredPath);
    return std::nullopt;
  }
  auto bytes = readFileBytes(found->file);
  if (!bytes) {
    if (error) *error = "cannot read " + found->file.string();
    return std::nullopt;
  }
  return decodeImage(*bytes, error);
}

}  // namespace supreme::model
