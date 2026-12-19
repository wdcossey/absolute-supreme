#include "level/discovery.hpp"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "core/strings.hpp"

namespace supreme::level {

std::string LevelRef::courseDir() const { return "Data/Levels/" + env + "/" + type + "/" + difficulty; }
std::string LevelRef::levelDataPath() const { return courseDir() + "/" + weather + "/Level_Data.txt"; }
std::string LevelRef::objectDataPath() const { return courseDir() + "/Object_Data.txt"; }
std::string LevelRef::aiPathsDir() const { return courseDir() + "/AI_Paths"; }
std::string LevelRef::name() const { return env + "/" + type + "/" + difficulty + "/" + weather; }

namespace {

std::vector<std::string> subdirs(const GameFs& fs, const std::string& dir) {
  std::vector<std::string> out;
  for (const std::string& name : fs.list(dir)) {
    const auto path = fs.resolve(GameFs::join(dir, name));
    std::error_code ec;
    if (path && std::filesystem::is_directory(*path, ec)) out.push_back(name);
  }
  return out;
}

}  // namespace

std::vector<LevelRef> findLevels(const GameFs& fs) {
  std::vector<LevelRef> out;
  const std::string base = "Data/Levels";
  if (!fs.exists(base)) return out;
  for (const std::string& env : subdirs(fs, base)) {
    const std::string pe = base + "/" + env;
    for (const std::string& type : subdirs(fs, pe)) {
      const std::string pt = pe + "/" + type;
      for (const std::string& diff : subdirs(fs, pt)) {
        const std::string pd = pt + "/" + diff;
        for (const std::string& weather : subdirs(fs, pd)) {
          LevelRef ref{env, type, diff, weather};
          if (fs.exists(ref.levelDataPath())) out.push_back(std::move(ref));
        }
      }
    }
  }
  std::sort(out.begin(), out.end(),
            [](const LevelRef& a, const LevelRef& b) { return toLowerAscii(a.name()) < toLowerAscii(b.name()); });
  return out;
}

}  // namespace supreme::level
