// Tests over the player's real game folder (set SUPREME_GAME_DIR). Skipped when it is not set.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/image.hpp"
#include "core/strings.hpp"
#include "core/vfs.hpp"
#include "test.hpp"

namespace fs = std::filesystem;
using namespace supreme;

namespace {

std::vector<fs::path> filesWithExtension(const fs::path& dir, std::string_view ext) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file() && endsWithIgnoreCase(it->path().filename().string(), ext)) out.push_back(it->path());
  return out;
}

fs::path dataDir() {
  GameFs gfs(test::gameDir());
  return gfs.resolve("Data").value_or(fs::path());
}

}  // namespace

TEST_CASE("data: every config .txt under Data parses [data]") {
  REQUIRE_GAME_DIR();
  const fs::path data = dataDir();
  REQUIRE(!data.empty());
  int ok = 0;
  std::vector<std::string> failures;
  for (const fs::path& p : filesWithExtension(data, ".txt")) {
    auto bytes = readFileBytes(p);
    REQUIRE(bytes);
    try {
      config::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
      ++ok;
    } catch (const config::ParseError& e) {
      failures.push_back(fs::relative(p, data).generic_string() + ": " + e.what());
    }
  }
  std::printf("    %d parsed, %zu failed\n", ok, failures.size());
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(ok > 1000);
  // Known: snd/announcer/lines.txt has a stray '}' (a sound list, not read with this parser).
  CHECK(failures.size() <= 1);
}

TEST_CASE("data: every TGA and JPEG under Data decodes [data]") {
  REQUIRE_GAME_DIR();
  const fs::path data = dataDir();
  REQUIRE(!data.empty());
  int ok = 0, empty = 0;
  std::vector<std::string> failures;
  for (const char* ext : {".tga", ".jpg"}) {
    for (const fs::path& p : filesWithExtension(data, ext)) {
      auto bytes = readFileBytes(p);
      REQUIRE(bytes);
      std::string error;
      auto img = decodeImage(*bytes, &error);
      if (!img) {
        failures.push_back(fs::relative(p, data).generic_string() + ": " + error);
      } else if (img->width == 0) {
        ++empty;
      } else {
        ++ok;
      }
    }
  }
  std::printf("    %d decoded, %d empty placeholders, %zu failed\n", ok, empty, failures.size());
  for (const auto& f : failures) std::printf("      %s\n", f.c_str());
  CHECK(ok > 3000);
  CHECK(failures.empty());
}
