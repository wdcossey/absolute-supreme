#include <filesystem>
#include <fstream>
#include <random>

#include "core/bytes.hpp"
#include "core/vfs.hpp"
#include "test.hpp"

namespace fs = std::filesystem;
using supreme::ByteReader;
using supreme::FormatError;
using supreme::GameFs;

namespace {

struct TempTree {
  fs::path root;
  TempTree() {
    std::random_device rd;
    root = fs::temp_directory_path() / ("supreme_vfs_test_" + std::to_string(rd()));
    fs::create_directories(root / "Data" / "Levels" / "Village" / "TRACKS");
    std::ofstream(root / "Data" / "Levels" / "Village" / "TRACKS" / "Level_Data.txt") << "a = 1;";
  }
  ~TempTree() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

}  // namespace

TEST_CASE("vfs: resolves mixed case and either slash") {
  TempTree t;
  GameFs gfs(t.root);
  auto p = gfs.resolve("data\\levels/village/Tracks\\level_data.TXT");
  REQUIRE(p);
  CHECK(p->filename() == "Level_Data.txt");
  CHECK(p->parent_path().filename() == "TRACKS");
  CHECK(gfs.exists("DATA/LEVELS"));
  CHECK(gfs.readText("data/levels/village/tracks/level_data.txt").value_or("") == "a = 1;");
}

TEST_CASE("vfs: missing paths, empty paths and .. are rejected") {
  TempTree t;
  GameFs gfs(t.root);
  CHECK(!gfs.resolve("data/levels/alpine"));
  CHECK(!gfs.resolve(""));
  CHECK(!gfs.resolve("  /  "));
  CHECK(!gfs.resolve("data/../data/levels"));
  CHECK(!gfs.readBytes("nope.bin"));
  CHECK(gfs.resolve("./data/./levels"));
  CHECK(gfs.list("data/levels").size() == 1);
  CHECK(GameFs::join("a/b", "c.txt") == "a/b/c.txt");
  CHECK(GameFs::join("a/b/", "c.txt") == "a/b/c.txt");
}

TEST_CASE("bytes: little-endian reads and bounds checks") {
  const std::uint8_t data[] = {1, 0, 0, 0, 0x00, 0x00, 0x80, 0x3f, 0xff};
  ByteReader r(data);
  CHECK(r.u32() == 1u);
  CHECK(r.f32() == 1.0f);
  CHECK(r.remaining() == 1);
  CHECK(r.u8() == 0xff);
  CHECK(r.atEnd());
  CHECK_THROWS(r.u8());
  ByteReader r2(data);
  CHECK_THROWS(r2.bytes(10));
  CHECK_THROWS(r2.seek(10));
}
