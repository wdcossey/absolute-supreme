// Unit tests for Supreme.asi code that runs without the game: config merging (plain and
// block-scoped keys), the built-in stock-data fixes, command-line parsing and the joystick
// data-format pairing.
// A tiny self-contained harness: build the supreme_tests target and run it (or `ctest`).
// Pass test names to run only those.
#include <windows.h>

#include <cstdio>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "cmdline.hpp"
#include "file_redirect.hpp"
#include "file_versions.hpp"
#include "replay.hpp"
#include "joystick_format.hpp"
#include "renderer.hpp"
#include "screenshots.hpp"
#include "stock_fixes.hpp"
#include "timer_fix.hpp"

namespace {

struct TestCase {
  const char* name;
  void (*fn)();
};

std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Register {
  Register(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

int g_failures = 0;

std::string show(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '\r') out += "\\r";
    else if (c == '\n') out += "\\n";
    else if (c == '\t') out += "\\t";
    else out += c;
  }
  return out + "\"";
}

void fail(const char* file, int line, const std::string& what) {
  ++g_failures;
  std::printf("  FAILED %s(%d): %s\n", file, line, what.c_str());
}

#define TEST(name)                         \
  void name();                             \
  const Register name##_register(#name, name); \
  void name()

#define CHECK(cond) \
  do { if (!(cond)) fail(__FILE__, __LINE__, #cond); } while (0)

#define CHECK_EQ(actual, expected)                                                                  \
  do {                                                                                              \
    const std::string a_ = (actual), e_ = (expected);                                               \
    if (a_ != e_) fail(__FILE__, __LINE__, std::string(#actual) + "\n    got      " + show(a_) +     \
                                               "\n    expected " + show(e_));                       \
  } while (0)

using supreme::FileOverride;
using supreme::LaunchOptions;
using supreme::files::mergeConfig;
using supreme::files::parseScopedKey;

FileOverride keys(std::initializer_list<std::pair<const std::string, std::string>> list) {
  FileOverride o;
  o.keys = list;
  return o;
}

// Object_Classes.txt-like text: two blocks share the key, one name ends with the other's.
const std::string kMeshes =
    "Valo_Tolppa_Mesh {\r\n"
    "trimesh_file\t= \"data/objects/vtolppa/tricnf.txt\";\r\n"
    "two_sided\t= 0;\r\n"
    "};\r\n"
    "\r\n"
    "Tolppa_Mesh {\r\n"
    "trimesh_file\t= \"data/levels/forest/objects/fire/tricnf.txt\";\r\n"
    "material_file\t= \"data/levels/village/objects/tulitolppa/matlist.txt\";\r\n"
    "};\r\n";

// ---------------------------------------------------------------------------------------------
// mergeConfig: plain keys (the behaviour from before block scoping; must not change)

// A Windows DLL has a version resource, the test program has none, and a missing file gives nothing.
TEST(versions_describe) {
  wchar_t system[MAX_PATH] = {}, self[MAX_PATH] = {};
  GetSystemDirectoryW(system, MAX_PATH);
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  const std::string windows = supreme::versions::describe(std::wstring(system) + L"\\kernel32.dll");
  CHECK(windows.find("Windows") != std::string::npos && windows.find("10.") != std::string::npos);
  CHECK_EQ(supreme::versions::describe(self), "no version information");
  CHECK_EQ(supreme::versions::describe(std::wstring(system) + L"\\no_such_file.dll"), "");
}

TEST(plain_key_replaced_in_every_block) {
  const std::string out = mergeConfig(kMeshes, keys({{"trimesh_file", "\"x\""}}));
  CHECK_EQ(out,
           "Valo_Tolppa_Mesh {\r\n"
           "trimesh_file\t= \"x\";\r\n"
           "two_sided\t= 0;\r\n"
           "};\r\n"
           "\r\n"
           "Tolppa_Mesh {\r\n"
           "trimesh_file\t= \"x\";\r\n"
           "material_file\t= \"data/levels/village/objects/tulitolppa/matlist.txt\";\r\n"
           "};\r\n");
}

TEST(plain_key_case_insensitive_keeps_file_spelling) {
  CHECK_EQ(mergeConfig("Width = 640;\nheight\t= 480;\n", keys({{"WIDTH", "1920"}})),
           "Width\t= 1920;\nheight\t= 480;\n");
}

TEST(plain_key_drops_indentation_as_before) {
  CHECK_EQ(mergeConfig(" name = \"a\";\n", keys({{"name", "\"b\""}})), "name\t= \"b\";\n");
}

TEST(plain_key_appended_when_missing) {
  CHECK_EQ(mergeConfig("a = 1;\n", keys({{"b", "2"}})), "a = 1;\nb\t= 2;\r\n");
  CHECK_EQ(mergeConfig("", keys({{"b", "2"}})), "b\t= 2;\r\n");
}

TEST(line_endings_preserved) {
  CHECK_EQ(mergeConfig("a = 1;\r\nb = 2;\r\n", keys({{"b", "3"}})), "a = 1;\r\nb\t= 3;\r\n");
  CHECK_EQ(mergeConfig("a = 1;\nb = 2;\n", keys({{"b", "3"}})), "a = 1;\nb\t= 3;\n");
  CHECK_EQ(mergeConfig("a = 1;\r\nb = 2;\n", keys({{"a", "0"}})), "a\t= 0;\r\nb = 2;\n");
  // Like before, a last line without a newline gets one.
  CHECK_EQ(mergeConfig("a = 1;", keys({{"a", "0"}})), "a\t= 0;\n");
}

TEST(replace_whole_file) {
  FileOverride o;
  o.replaceWhole = true;
  o.content = "German";
  CHECK_EQ(mergeConfig("English", o), "German");
}

TEST(no_overrides_returns_text_unchanged) {
  CHECK_EQ(mergeConfig(kMeshes, FileOverride{}), kMeshes);
}

// ---------------------------------------------------------------------------------------------
// mergeConfig: block-scoped keys

TEST(scoped_key_only_in_named_block) {
  std::vector<std::string> unmatched;
  const std::string out = mergeConfig(
      kMeshes, keys({{"Tolppa_Mesh.trimesh_file", "\"data/levels/village/objects/tulitolppa/tricnf.txt\""}}),
      &unmatched);
  CHECK_EQ(out,
           "Valo_Tolppa_Mesh {\r\n"
           "trimesh_file\t= \"data/objects/vtolppa/tricnf.txt\";\r\n"
           "two_sided\t= 0;\r\n"
           "};\r\n"
           "\r\n"
           "Tolppa_Mesh {\r\n"
           "trimesh_file\t= \"data/levels/village/objects/tulitolppa/tricnf.txt\";\r\n"
           "material_file\t= \"data/levels/village/objects/tulitolppa/matlist.txt\";\r\n"
           "};\r\n");
  CHECK(unmatched.empty());
}

TEST(scoped_key_case_insensitive) {
  const std::string out = mergeConfig(kMeshes, keys({{"tolppa_mesh.TRIMESH_FILE", "\"x\""}}));
  CHECK(out.find("Tolppa_Mesh {\r\ntrimesh_file\t= \"x\";\r\n") != std::string::npos);
  CHECK(out.find("vtolppa/tricnf.txt") != std::string::npos);
}

TEST(scoped_header_on_line_before_brace) {
  const std::string text =
      "material\r\n"
      "{\r\n"
      "\tmaterial_name = \"a.TGA\";\r\n"
      "\ttexture = \"data/boards/a.TGA\";\r\n"
      "};\r\n"
      "texture = \"outside\";\r\n";
  CHECK_EQ(mergeConfig(text, keys({{"material.texture", "\"b.tga\""}})),
           "material\r\n"
           "{\r\n"
           "\tmaterial_name = \"a.TGA\";\r\n"
           "\ttexture\t= \"b.tga\";\r\n"
           "};\r\n"
           "texture = \"outside\";\r\n");
}

TEST(scoped_nested_matches_innermost_block) {
  const std::string text =
      "Outer {\n"
      "\tInner {\n"
      "\t\tkey = 1;\n"
      "\t};\n"
      "\tkey = 2;\n"
      "};\n";
  CHECK_EQ(mergeConfig(text, keys({{"Inner.key", "9"}})),
           "Outer {\n\tInner {\n\t\tkey\t= 9;\n\t};\n\tkey = 2;\n};\n");
  CHECK_EQ(mergeConfig(text, keys({{"Outer.key", "9"}})),
           "Outer {\n\tInner {\n\t\tkey = 1;\n\t};\n\tkey\t= 9;\n};\n");
  CHECK_EQ(mergeConfig(text, keys({{"Outer.Inner.key", "9"}})),
           "Outer {\n\tInner {\n\t\tkey\t= 9;\n\t};\n\tkey = 2;\n};\n");
}

TEST(scoped_nested_path_selects_parent) {
  // Land_Materials.txt-like: the same inner block name under different parents.
  const std::string text =
      "Snow\n{\n\tConfig_Entry {\n\t\ttextures\t= 1;\n\t};\n};\n"
      "Ice\n{\n\tConfig_Entry {\n\t\ttextures\t= 1;\n\t};\n};\n";
  CHECK_EQ(mergeConfig(text, keys({{"Ice.Config_Entry.textures", "2"}})),
           "Snow\n{\n\tConfig_Entry {\n\t\ttextures\t= 1;\n\t};\n};\n"
           "Ice\n{\n\tConfig_Entry {\n\t\ttextures\t= 2;\n\t};\n};\n");
  CHECK_EQ(mergeConfig(text, keys({{"Config_Entry.textures", "2"}})),
           "Snow\n{\n\tConfig_Entry {\n\t\ttextures\t= 2;\n\t};\n};\n"
           "Ice\n{\n\tConfig_Entry {\n\t\ttextures\t= 2;\n\t};\n};\n");
  // The path must end at the innermost block: "Ice.textures" is not directly in Ice.
  std::vector<std::string> unmatched;
  const std::string out = mergeConfig(text, keys({{"Ice.textures", "2"}}), &unmatched);
  CHECK(out.find("textures\t= 2;") != std::string::npos);  // inserted directly into Ice instead
  CHECK_EQ(out.substr(out.find("Ice")),
           "Ice\n{\n\tConfig_Entry {\n\t\ttextures\t= 1;\n\t};\n\ttextures\t= 2;\n};\n");
  CHECK(unmatched.empty());
}

TEST(scoped_repeated_blocks_all_changed_and_missing_inserted) {
  // ingamecamera.txt-like: one space indentation, the second camera lacks min_height.
  const std::string text =
      "in_game_camera {\r\n"
      " name = \"first person\";\r\n"
      " min_height = 0.3;\r\n"
      "};\r\n"
      "\r\n"
      "in_game_camera {\r\n"
      " name = \"Behind 1\";\r\n"
      "};\r\n";
  CHECK_EQ(mergeConfig(text, keys({{"in_game_camera.min_height", "1"}})),
           "in_game_camera {\r\n"
           " name = \"first person\";\r\n"
           " min_height\t= 1;\r\n"
           "};\r\n"
           "\r\n"
           "in_game_camera {\r\n"
           " name = \"Behind 1\";\r\n"
           " min_height\t= 1;\r\n"
           "};\r\n");
}

TEST(scoped_inserted_into_empty_block) {
  CHECK_EQ(mergeConfig("Empty {\n};\n", keys({{"Empty.k", "1"}})), "Empty {\n\tk\t= 1;\n};\n");
}

TEST(scoped_unmatched_block_skipped_and_reported) {
  std::vector<std::string> unmatched;
  const std::string out = mergeConfig(kMeshes, keys({{"No_Such_Mesh.trimesh_file", "\"x\""}}), &unmatched);
  CHECK_EQ(out, kMeshes);  // nothing appended
  CHECK(unmatched.size() == 1 && unmatched[0] == "No_Such_Mesh.trimesh_file");
}

TEST(scoped_invalid_names_reported) {
  std::vector<std::string> unmatched;
  const std::string out = mergeConfig(kMeshes, keys({{".k", "1"}, {"A..k", "1"}, {"A.", "1"}}), &unmatched);
  CHECK_EQ(out, kMeshes);
  CHECK(unmatched.size() == 3);
}

TEST(scoped_beats_plain_key) {
  std::vector<std::string> unmatched;
  const std::string out =
      mergeConfig(kMeshes, keys({{"trimesh_file", "\"all\""}, {"Tolppa_Mesh.trimesh_file", "\"one\""}}), &unmatched);
  CHECK_EQ(out,
           "Valo_Tolppa_Mesh {\r\n"
           "trimesh_file\t= \"all\";\r\n"
           "two_sided\t= 0;\r\n"
           "};\r\n"
           "\r\n"
           "Tolppa_Mesh {\r\n"
           "trimesh_file\t= \"one\";\r\n"
           "material_file\t= \"data/levels/village/objects/tulitolppa/matlist.txt\";\r\n"
           "};\r\n");
  CHECK(unmatched.empty());
}

TEST(scoped_longer_path_wins) {
  const std::string text = "A {\n\tB {\n\t\tk = 0;\n\t};\n};\nB {\n\tk = 0;\n};\n";
  std::vector<std::string> unmatched;
  CHECK_EQ(mergeConfig(text, keys({{"B.k", "1"}, {"A.B.k", "2"}}), &unmatched),
           "A {\n\tB {\n\t\tk\t= 2;\n\t};\n};\nB {\n\tk\t= 1;\n};\n");
  CHECK(unmatched.empty());
}

TEST(scoped_multiline_value_does_not_close_block) {
  // Object_Data.txt-like spline: the value's own "};" must not end the block.
  const std::string text =
      "Spline {\n"
      "control_points\t= {\n"
      "{2.18434,0,117.541},\n"
      "{106.505,-52.5908,187.105}\n"
      "};\n"
      "transparent\t= 0;\n"
      "};\n"
      "transparent\t= 0;\n";
  CHECK_EQ(mergeConfig(text, keys({{"Spline.transparent", "1"}})),
           "Spline {\n"
           "control_points\t= {\n"
           "{2.18434,0,117.541},\n"
           "{106.505,-52.5908,187.105}\n"
           "};\n"
           "transparent\t= 1;\n"
           "};\n"
           "transparent\t= 0;\n");
  CHECK_EQ(mergeConfig(text, keys({{"Spline.safety_spline", "0"}})),
           "Spline {\n"
           "control_points\t= {\n"
           "{2.18434,0,117.541},\n"
           "{106.505,-52.5908,187.105}\n"
           "};\n"
           "transparent\t= 0;\n"
           "safety_spline\t= 0;\n"
           "};\n"
           "transparent\t= 0;\n");
}

TEST(scoped_ignores_braces_in_comments_quotes_and_one_line_blocks) {
  const std::string text =
      "// font_name {\n"
      "Charasteristics {Rossignol \"Sty{lus\"};\n"
      "Font {\n"
      "name = \"{\";  // }\n"
      "size = 1;\n"
      "};\n"
      "frame { revontuli {mesh_name = \"x\"; }; general { weight = 88.0; }; };\n"
      "size = 1;\n";
  CHECK_EQ(mergeConfig(text, keys({{"Font.size", "2"}})),
           "// font_name {\n"
           "Charasteristics {Rossignol \"Sty{lus\"};\n"
           "Font {\n"
           "name = \"{\";  // }\n"
           "size\t= 2;\n"
           "};\n"
           "frame { revontuli {mesh_name = \"x\"; }; general { weight = 88.0; }; };\n"
           "size = 1;\n");
  // Keys inside one-line blocks are not reachable.
  std::vector<std::string> unmatched;
  mergeConfig(text, keys({{"general.weight", "1"}}), &unmatched);
  CHECK(unmatched.size() == 1);
}

TEST(scoped_anonymous_block_not_named_by_previous_key) {
  // Available_Boards.txt-like: a bare "{" after a key line or at the top is anonymous.
  std::vector<std::string> unmatched;
  const std::string text = "x = 1;\n{\n\t\"Board_1\",1,\n}\n";
  CHECK_EQ(mergeConfig(text, keys({{"x.k", "1"}}), &unmatched), text);
  CHECK(unmatched.size() == 1);
}

TEST(parse_scoped_key) {
  auto s = parseScopedKey("trimesh_file");
  CHECK(s.valid && s.blocks.empty() && s.key == "trimesh_file");
  s = parseScopedKey("Outer.Inner.key");
  CHECK(s.valid && s.blocks.size() == 2 && s.blocks[0] == "Outer" && s.blocks[1] == "Inner" && s.key == "key");
  CHECK(!parseScopedKey("").valid);
  CHECK(!parseScopedKey("A.").valid);
  CHECK(!parseScopedKey(".k").valid);
  CHECK(!parseScopedKey("A..k").valid);
}

// ---------------------------------------------------------------------------------------------
// Stock data fixes

const char* kVillageHardDay = "data/levels/village/tracks/hard/day/level_data.txt";
// No install here, so every fix that stands in for a missing file applies.
const std::wstring kNoInstall = L"Z:\\no-such-supreme-install\\";

TEST(stock_fixes_all_applied) {
  std::map<supreme::RelativePath, FileOverride> files;
  const int added = supreme::fixes::addStockDataFixes(kNoInstall, files);
  CHECK(added == 13);
  CHECK(files.size() == 13);
  CHECK_EQ(files[kVillageHardDay].keys["shadow_map_file"], "\"data/levels/village/tracks/hard/day/shadow.qua\"");
}

TEST(stock_fixes_command_line_override_wins) {
  std::map<supreme::RelativePath, FileOverride> files;
  files[kVillageHardDay].keys["Shadow_Map_File"] = "\"mine\"";
  CHECK(supreme::fixes::addStockDataFixes(kNoInstall, files) == 12);
  CHECK(files[kVillageHardDay].keys.size() == 1);
  CHECK_EQ(files[kVillageHardDay].keys["Shadow_Map_File"], "\"mine\"");
}

TEST(stock_fixes_whole_file_replacement_wins) {
  std::map<supreme::RelativePath, FileOverride> files;
  files[kVillageHardDay].replaceWhole = true;
  CHECK(supreme::fixes::addStockDataFixes(kNoInstall, files) == 12);
  CHECK(files[kVillageHardDay].keys.empty());
}

TEST(stock_fixes_skipped_where_the_install_has_the_file) {
  wchar_t temp[MAX_PATH];
  GetTempPathW(MAX_PATH, temp);
  const std::wstring dir = std::wstring(temp) + L"supreme_tests_install\\";
  const std::wstring shadowDir = dir + L"data\\levels\\alpine\\tracks\\hard\\day\\";
  CreateDirectoryW(dir.c_str(), nullptr);
  for (const wchar_t* sub : {L"data", L"data\\levels", L"data\\levels\\alpine", L"data\\levels\\alpine\\tracks",
                             L"data\\levels\\alpine\\tracks\\hard", L"data\\levels\\alpine\\tracks\\hard\\day"}) {
    CreateDirectoryW((dir + sub).c_str(), nullptr);
  }
  const std::wstring shadow = shadowDir + L"shadow.qua.bin";
  CloseHandle(CreateFileW(shadow.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
  std::map<supreme::RelativePath, FileOverride> files;
  const int added = supreme::fixes::addStockDataFixes(dir, files);
  DeleteFileW(shadow.c_str());
  CHECK(added == 12);
  CHECK(files.count("data/levels/alpine/tracks/hard/day/level_data.txt") == 0);
}

TEST(stock_fixes_merge_through_parsed_command_line) {
  LaunchOptions o = supreme::parseArguments(
      {"--file", "Data/Levels/Village/Tracks/Hard/Day/Level_Data.txt:shadow_map_file=\"mine\""});
  supreme::fixes::addStockDataFixes(kNoInstall, o.files);
  const std::string out = mergeConfig("shadow_map_file\t= \"data/levels/village/tracks/easy/day/shadow.qua\";\r\n",
                                      o.files[kVillageHardDay]);
  CHECK_EQ(out, "shadow_map_file\t= \"mine\";\r\n");
}

TEST(overridden_by_player_scoped_fix) {
  using supreme::fixes::overriddenByPlayer;
  CHECK(overriddenByPlayer(keys({{"tolppa_mesh.TRIMESH_FILE", "1"}}), "Tolppa_Mesh.trimesh_file"));
  CHECK(overriddenByPlayer(keys({{"trimesh_file", "1"}}), "Tolppa_Mesh.trimesh_file"));  // plain: whole file
  CHECK(!overriddenByPlayer(keys({{"Valo_Tolppa_Mesh.trimesh_file", "1"}}), "Tolppa_Mesh.trimesh_file"));
  CHECK(!overriddenByPlayer(keys({{"material_file", "1"}}), "Tolppa_Mesh.trimesh_file"));
  CHECK(!overriddenByPlayer(keys({{"Tolppa_Mesh.trimesh_file", "1"}}), "trimesh_file"));
  CHECK(!overriddenByPlayer(FileOverride{}, "shadow_map_file"));
}

// ---------------------------------------------------------------------------------------------
// Command line (--file and a few side-effect-free flags)

TEST(cmdline_file_plain_key) {
  const LaunchOptions o = supreme::parseArguments({"--file", "Data\\Detail_Config.txt:player_shadow=0"});
  CHECK(o.warnings.empty());
  CHECK(o.files.size() == 1);
  CHECK_EQ(o.files.at("data/detail_config.txt").keys.at("player_shadow"), "0");
}

TEST(cmdline_file_scoped_key_with_dots_in_path_and_value) {
  const LaunchOptions o = supreme::parseArguments(
      {"--file",
       "Data/General/night/Object_Classes.txt:Tolppa_Mesh.trimesh_file=\"data/levels/village/objects/tulitolppa/"
       "tricnf.txt\""});
  CHECK(o.warnings.empty());
  CHECK_EQ(o.files.at("data/general/night/object_classes.txt").keys.at("Tolppa_Mesh.trimesh_file"),
           "\"data/levels/village/objects/tulitolppa/tricnf.txt\"");
}

TEST(cmdline_file_inline_value_and_colons_in_value) {
  const LaunchOptions o = supreme::parseArguments(
      {"--file=rd_config.txt:api_name=\"a:b=c\"", "--file", "/Data/General/ingamecamera.txt:Outer.Inner.k=1.5"});
  CHECK(o.warnings.empty());
  CHECK_EQ(o.files.at("rd_config.txt").keys.at("api_name"), "\"a:b=c\"");
  CHECK_EQ(o.files.at("data/general/ingamecamera.txt").keys.at("Outer.Inner.k"), "1.5");
}

TEST(cmdline_file_bad_values_warn) {
  for (const char* bad : {"no_colon=1", "x.txt:=1", "x.txt:key", ":key=1", "x.txt:.k=1", "x.txt:A..k=1",
                          "x.txt:A.=1"}) {
    const LaunchOptions o = supreme::parseArguments({"--file", bad});
    if (o.warnings.size() != 1 || !o.files.empty()) fail(__FILE__, __LINE__, std::string("accepted ") + bad);
  }
  const LaunchOptions o = supreme::parseArguments({"--file"});
  CHECK(o.warnings.size() == 1);
}

TEST(cmdline_other_flags) {
  const LaunchOptions o = supreme::parseArguments(
      {"-p", "--render-distance", "600", "--set", "DirectInput.DeviceFilter=all", "--play", "--bogus"});
  CHECK(o.play.enabled && o.play.viaFlag);
  CHECK_EQ(o.files.at("data/detail_config.txt").keys.at("visibility_cube_width"), "600");
  CHECK_EQ(o.ini.at("directinput.devicefilter"), "all");
  CHECK(o.warnings.size() == 1);
}

TEST(replay_spec_forms) {
  using supreme::replay::Spec;
  using supreme::replay::parseSpec;
  CHECK(parseSpec("guide").kind == Spec::Kind::Guide);
  CHECK(parseSpec("GUIDE").kind == Spec::Kind::Guide);
  CHECK(parseSpec("0").kind == Spec::Kind::Slot && parseSpec("0").slot == 0);
  CHECK(parseSpec("4").kind == Spec::Kind::Slot && parseSpec("4").slot == 4);
  CHECK(parseSpec("5").kind == Spec::Kind::Path);  // not a slot: taken as a file name (checked at start)
  CHECK(parseSpec("my.dat").kind == Spec::Kind::Path && parseSpec("my.dat").path == "my.dat");
  CHECK(parseSpec("Last").kind == Spec::Kind::Last);
  CHECK(parseSpec("").kind == Spec::Kind::None);
}

TEST(replay_track_from_path) {
  std::string env, type, level;
  CHECK(supreme::replay::trackFromPath("Data/Levels/Village/Tracks/Easy/replays/Replay_0.dat", env, type, level));
  CHECK_EQ(env, "Village");
  CHECK_EQ(type, "Tracks");
  CHECK_EQ(level, "Easy");
  CHECK(supreme::replay::trackFromPath("C:\\Games\\Supreme\\data\\levels\\Alpine\\HALFPIPE\\Easy\\REPLAYS\\guide.dat", env,
                                       type, level));
  CHECK_EQ(env, "Alpine");
  CHECK_EQ(type, "HALFPIPE");
  // Ours: Replays/ENV/TYPE/LEVEL/FILE.
  CHECK(supreme::replay::trackFromPath("Replays\\Forest\\TRACKS\\Hard\\20261224-201500.dat", env, type, level));
  CHECK_EQ(env, "Forest");
  CHECK_EQ(level, "Hard");
  CHECK(!supreme::replay::trackFromPath("replays/Replay_0.dat", env, type, level));
  CHECK(!supreme::replay::trackFromPath("Data/Levels/Village/Tracks/Easy/Replay_0.dat", env, type, level));
}

TEST(benchmark_option_sets_play_and_replay) {
  const LaunchOptions live = supreme::parseArguments({"--benchmark"});
  CHECK(live.warnings.empty() && live.benchmark && live.benchmarkReplay.empty() && live.play.enabled);
  CHECK_EQ(live.files.at("data/detail_config.txt").keys.at("benchmark_mode"), "1");
  CHECK(supreme::parseArguments({"--benchmark", "--time", "night"}).play.time == "night");  // value omitted

  const LaunchOptions o = supreme::parseArguments({"--benchmark", "Data/Levels/Village/Tracks/Easy/replays/Replay_0.dat"});
  CHECK(o.warnings.empty() && o.benchmark);
  CHECK_EQ(o.benchmarkReplay, "Data/Levels/Village/Tracks/Easy/replays/Replay_0.dat");
  CHECK(o.play.enabled && o.play.viaFlag);
  CHECK_EQ(o.play.env, "Village");
  CHECK_EQ(o.play.level, "Easy");

  // --play names the track; a slot then comes from it. --play wins over a path's track either way.
  const LaunchOptions slot = supreme::parseArguments({"--play", "forest/hard", "--benchmark", "2"});
  CHECK_EQ(slot.play.env, "forest");
  CHECK_EQ(slot.benchmarkReplay, "2");
  const LaunchOptions both =
      supreme::parseArguments({"--play", "alpine/easy", "--benchmark", "Data/Levels/Village/Tracks/Easy/replays/x.dat"});
  CHECK_EQ(both.play.env, "alpine");
}

TEST(replay_option_sets_play_and_track) {
  const LaunchOptions o = supreme::parseArguments({"--replay", "Replays/Village/Tracks/Easy/20261224-201500.dat"});
  CHECK(o.warnings.empty() && o.play.enabled && o.play.viaFlag && !o.benchmark);
  CHECK_EQ(o.play.env, "Village");
  CHECK_EQ(o.replay, "Replays/Village/Tracks/Easy/20261224-201500.dat");
  CHECK(supreme::parseArguments({"--replay", "last"}).play.env.empty());  // settled from the file found
  CHECK(!supreme::parseArguments({"--replay"}).warnings.empty());         // needs a value
}

TEST(replay_last_is_the_newest_saved_file) {
  namespace fs = std::filesystem;
  const fs::path game = fs::temp_directory_path() / ("supreme_tests_replay_" + std::to_string(GetCurrentProcessId()));
  const std::wstring dir = game.wstring() + L"\\";
  LaunchOptions none = supreme::parseArguments({"--replay", "last"});
  supreme::replay::settleLast(dir, none);
  CHECK_EQ(none.replay, "last");
  supreme::replay::prepare(dir, none);
  CHECK(none.replay.empty() && none.warnings.size() == 1);

  auto save = [&](const char* track, const char* name, int minutesAgo) {
    fs::create_directories(game / "Replays" / track);
    const fs::path file = game / "Replays" / track / name;
    std::ofstream(file) << "x";
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::minutes(minutesAgo));
  };
  save("Village/Tracks/Easy", "a.dat", 10);
  save("Alpine/Tracks/Hard", "b.dat", 5);
  save("Alpine/Tracks/Hard", "notes.txt", 1);

  LaunchOptions any = supreme::parseArguments({"--replay", "last"});
  supreme::replay::settleLast(dir, any);
  CHECK_EQ(any.replay, "Replays\\Alpine\\Tracks\\Hard\\b.dat");
  CHECK_EQ(any.play.env, "Alpine");
  supreme::replay::prepare(dir, any);
  CHECK(any.warnings.empty() && !any.replay.empty());

  LaunchOptions village = supreme::parseArguments({"--play", "village/easy", "--replay", "last"});
  supreme::replay::settleLast(dir, village);
  CHECK(village.replay.size() > 5 && village.replay.substr(village.replay.size() - 5) == "a.dat");
  fs::remove_all(game);
}

// ---------------------------------------------------------------------------------------------
// renderer::prepare: what the game reads from rd_config.txt. It loads srDD_<api_name>.dll, so another name
// for a driver (DirectX9 for D3D9) must arrive as the driver's own.

struct Prepared {
  std::string driver;
  std::map<supreme::RelativePath, FileOverride> files;

  std::string key(const char* name) const {
    const auto f = files.find("rd_config.txt");
    if (f == files.end()) return "(no override)";
    const auto k = f->second.keys.find(name);
    return k == f->second.keys.end() ? "(no override)" : k->second;
  }
};

Prepared prepareRenderer(const std::string& configured, const std::string& ini, std::vector<std::string> arguments = {},
                         std::vector<std::wstring> drivers = {L"srDD_Vulkan.dll", L"srDD_D3D9.dll"}) {
  wchar_t temp[MAX_PATH];
  GetTempPathW(MAX_PATH, temp);
  const std::wstring dir = std::wstring(temp) + L"supreme_tests_" + std::to_wstring(GetCurrentProcessId()) + L"\\";
  const std::wstring path = dir + L"rd_config.txt";
  CreateDirectoryW(dir.c_str(), nullptr);
  FILE* f = nullptr;
  if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
    std::fprintf(f, "api_name\t= \"%s\";\r\ncard_id\t= 3;\r\n", configured.c_str());
    std::fclose(f);
  } else {
    fail(__FILE__, __LINE__, "cannot write the test rd_config.txt");
  }
  for (const std::wstring& driver : drivers) std::ofstream(std::filesystem::path(dir + driver)) << "x";
  Prepared p;
  p.files = supreme::parseArguments(arguments).files;
  p.driver = supreme::renderer::prepare(dir, {ini}, p.files);
  DeleteFileW(path.c_str());
  for (const std::wstring& driver : drivers) DeleteFileW((dir + driver).c_str());
  RemoveDirectoryW(dir.c_str());
  return p;
}

TEST(renderer_names) {
  using supreme::renderer::canonicalName;
  CHECK_EQ(canonicalName("directx7"), "DirectX7");
  CHECK_EQ(canonicalName("d3d9"), "D3D9");
  CHECK_EQ(canonicalName("DirectX9"), "D3D9");
  CHECK_EQ(canonicalName("directx9"), "D3D9");
  CHECK_EQ(canonicalName("DirectX8"), "");
}

TEST(renderer_directx9_reaches_the_game_as_d3d9) {
  for (const char* name : {"DirectX9", "directx9", "D3D9"}) {
    const Prepared flag = prepareRenderer("DirectX7", "DirectX7", {"--renderer", name});
    CHECK_EQ(flag.driver, "D3D9");
    CHECK_EQ(flag.key("api_name"), "\"D3D9\"");
    CHECK_EQ(flag.key("card_id"), "0");

    const Prepared ini = prepareRenderer("DirectX7", name);
    CHECK_EQ(ini.driver, "D3D9");
    CHECK_EQ(ini.key("api_name"), "\"D3D9\"");
    CHECK_EQ(ini.key("card_id"), "0");
  }
  const Prepared config = prepareRenderer("DirectX9", "config");
  CHECK_EQ(config.driver, "D3D9");
  CHECK_EQ(config.key("api_name"), "\"D3D9\"");
}

TEST(renderer_other_names_as_before) {
  const Prepared agrees = prepareRenderer("DirectX7", "DirectX7");
  CHECK_EQ(agrees.driver, "DirectX7");
  CHECK_EQ(agrees.key("api_name"), "(no override)");
  const Prepared config = prepareRenderer("OpenGL", "config");
  CHECK_EQ(config.driver, "OpenGL");
  CHECK_EQ(config.key("api_name"), "(no override)");
  CHECK_EQ(prepareRenderer("DirectX7", "DirectX7", {"--renderer", "Unknown"}).key("api_name"), "\"Unknown\"");
}

// Our drivers always go through the override, also when rd_config.txt agrees: the start-up test may change it.
TEST(renderer_vulkan_is_overridden_even_if_config_agrees) {
  for (const char* configured : {"DirectX7", "Vulkan"}) {
    const Prepared p = prepareRenderer(configured, "Vulkan");
    CHECK_EQ(p.driver, "Vulkan");
    CHECK_EQ(p.key("api_name"), "\"Vulkan\"");
    CHECK_EQ(p.key("card_id"), "0");
  }
  CHECK_EQ(prepareRenderer("DirectX7", "NoSuchRenderer").driver, "Vulkan");
  CHECK_EQ(prepareRenderer("DirectX7", "Vulkan", {"--card", "2"}).key("card_id"), "2");
}

// Supreme.ini's choice falls back when its file is missing; a renderer from the command line never does.
TEST(renderer_missing_files_fall_back) {
  CHECK_EQ(prepareRenderer("DirectX7", "Vulkan", {}, {L"srDD_D3D9.dll"}).key("api_name"), "\"D3D9\"");
  const Prepared none = prepareRenderer("DirectX7", "Vulkan", {}, {});
  CHECK_EQ(none.driver, "DirectX7");
  CHECK_EQ(none.key("api_name"), "(no override)");
  CHECK_EQ(prepareRenderer("OpenGL", "D3D9", {}, {L"srDD_Vulkan.dll"}).key("api_name"), "\"DirectX7\"");
  CHECK_EQ(prepareRenderer("DirectX7", "DirectX7", {"--renderer", "Vulkan"}, {}).driver, "Vulkan");
}

TEST(renderer_probe_order) {
  wchar_t temp[MAX_PATH];
  GetTempPathW(MAX_PATH, temp);
  const std::wstring dir = std::wstring(temp) + L"supreme_tests_probe_" + std::to_wstring(GetCurrentProcessId()) + L"\\";
  std::filesystem::create_directory(dir);
  for (const wchar_t* name : {L"srDD_Vulkan.dll", L"srDD_D3D9.dll"}) std::ofstream(std::filesystem::path(dir + name)) << "x";
  std::string asked;
  const auto run = [&](const std::string& start, const std::string& working) {
    asked.clear();
    return supreme::renderer::firstUsable(dir, start, [&](const std::string& driver, std::string& detail) {
      asked += driver + " ";
      detail = "test";
      return driver == working;
    });
  };
  CHECK_EQ(run("Vulkan", "Vulkan"), "Vulkan");
  CHECK_EQ(asked, "Vulkan ");
  CHECK_EQ(run("Vulkan", "D3D9"), "D3D9");
  CHECK_EQ(asked, "Vulkan D3D9 ");
  CHECK_EQ(run("Vulkan", ""), "DirectX7");
  CHECK_EQ(run("D3D9", "Vulkan"), "DirectX7");  // never back up the list
  CHECK_EQ(run("OpenGL", ""), "OpenGL");
  CHECK_EQ(asked, "");
  std::filesystem::remove_all(dir);
}

// ---------------------------------------------------------------------------------------------
// joystick::formatOffsets (#53): the c_dfDIJoystick offset each device object gets

namespace js = supreme::joystick;

constexpr DWORD axisId(DWORD n) { return DIDFT_ABSAXIS | DIDFT_MAKEINSTANCE(n); }
constexpr DWORD buttonId(DWORD n) { return DIDFT_PSHBUTTON | DIDFT_MAKEINSTANCE(n); }

std::string hex(DWORD v) {
  char b[16];
  std::snprintf(b, sizeof(b), "0x%lx", v);
  return b;
}

TEST(joystick_format_is_c_dfDIJoystick) {
  const DIDATAFORMAT& f = js::standardFormat();
  CHECK(f.dwNumObjs == 44 && f.dwDataSize == sizeof(DIJOYSTATE) && f.dwFlags == DIDF_ABSAXIS);
  CHECK(f.rgodf[1].pguid == &GUID_YAxis && f.rgodf[1].dwOfs == 4);
  CHECK(f.rgodf[8].pguid == &GUID_POV && f.rgodf[8].dwOfs == 0x20);
  CHECK(f.rgodf[12].pguid == nullptr && f.rgodf[12].dwOfs == 0x30 && f.rgodf[43].dwOfs == 0x4f);
  CHECK(f.rgodf[0].dwType == 0x80ffff03 && f.rgodf[8].dwType == 0x80ffff10 && f.rgodf[12].dwType == 0x80ffff0c);
}

// A DualSense in the order Wine enumerates it: axes as the HID report has them (X Y Z Rz Rx Ry),
// a vendor axis, the hat, 14 buttons. Each lands at its DIJOYSTATE place, not at its index.
TEST(joystick_offsets_dualsense_order) {
  std::vector<js::Object> objects = {
      {GUID_XAxis, axisId(0)},  {GUID_YAxis, axisId(1)},  {GUID_ZAxis, axisId(2)}, {GUID_RzAxis, axisId(3)},
      {GUID_RxAxis, axisId(4)}, {GUID_RyAxis, axisId(5)}, {GUID_Unknown, axisId(6)},
      {GUID_POV, DIDFT_POV | DIDFT_MAKEINSTANCE(0)}};
  for (DWORD b = 0; b < 14; ++b) objects.push_back({GUID_Button, buttonId(b)});
  const std::vector<DWORD> o = js::formatOffsets(objects, js::standardFormat());
  CHECK(o.size() == objects.size());
  const DWORD expected[] = {0x0, 0x4, 0x8, 0x14, 0xc, 0x10, js::kUnmatched, 0x20};
  for (size_t i = 0; i < 8; ++i) CHECK_EQ(hex(o[i]), hex(expected[i]));
  for (DWORD b = 0; b < 14; ++b) CHECK_EQ(hex(o[8 + b]), hex(0x30 + b));
}

// Wine lists a DualSense's axes backwards (seen in Lutris): Ry Rx Rz Z Y X, hat, buttons, and a
// collection. Reported in format order the game finds X first and Y second, as on Windows.
TEST(joystick_offsets_wine_reverse_axes) {
  std::vector<js::Object> objects = {
      {GUID_RyAxis, axisId(4)}, {GUID_RxAxis, axisId(3)}, {GUID_RzAxis, axisId(5)},
      {GUID_ZAxis, axisId(2)},  {GUID_YAxis, axisId(1)},  {GUID_XAxis, axisId(0)},
      {GUID_POV, DIDFT_POV | DIDFT_MAKEINSTANCE(0)},      {GUID_Button, buttonId(0)},
      {GUID_Button, buttonId(1)}, {GUID_Unknown, DIDFT_COLLECTION | DIDFT_NODATA}};
  const std::vector<DWORD> o = js::formatOffsets(objects, js::standardFormat());
  const DWORD expected[] = {0x10, 0xc, 0x14, 0x8, 0x4, 0x0, 0x20, 0x30, 0x31, js::kUnmatched};
  for (size_t i = 0; i < objects.size(); ++i) CHECK_EQ(hex(o[i]), hex(expected[i]));
  const std::vector<size_t> order = js::reportOrder(o);
  const size_t expectedOrder[] = {5, 4, 3, 1, 0, 2, 6, 7, 8, 9};
  CHECK(order.size() == objects.size());
  for (size_t i = 0; i < order.size(); ++i) CHECK(order[i] == expectedOrder[i]);
}

// Sliders fill the two slider slots in order; a 33rd button has no place.
TEST(joystick_offsets_sliders_and_overflow) {
  std::vector<js::Object> objects = {{GUID_Slider, axisId(0)}, {GUID_Slider, axisId(1)}, {GUID_Slider, axisId(2)}};
  for (DWORD b = 0; b < 33; ++b) objects.push_back({GUID_Button, buttonId(b)});
  const std::vector<DWORD> o = js::formatOffsets(objects, js::standardFormat());
  CHECK_EQ(hex(o[0]), "0x18");
  CHECK_EQ(hex(o[1]), "0x1c");
  CHECK_EQ(hex(o[2]), hex(js::kUnmatched));
  CHECK_EQ(hex(o[3 + 31]), "0x4f");
  CHECK_EQ(hex(o[3 + 32]), hex(js::kUnmatched));
}

// F4 numbering continues after the highest existing file; other names don't count.
TEST(screenshots_next_number) {
  using supreme::screenshots::nextNumber;
  CHECK(nextNumber({}, "pic") == 0);
  CHECK(nextNumber({"housemarque.txt", "img00007.tga", "pic.tga", "picture.tga", "pic00001.png"}, "pic") == 0);
  CHECK(nextNumber({"pic00000.tga"}, "pic") == 1);
  CHECK(nextNumber({"pic00002.tga", "PIC00010.TGA", "pic00003.tga"}, "pic") == 11);
  CHECK(nextNumber({"pic00002.tga", "img00007.tga"}, "img") == 8);
  CHECK(nextNumber({"pic100000.tga"}, "pic") == 100001);
  CHECK(nextNumber({"pic999999999999.tga", "pic-0001.tga"}, "pic") == 0);
}

// The engine clock's readings: higher ones pass, a lower one gives the highest so far.
TEST(timer_never_backwards) {
  using supreme::timer::neverBackwards;
  CHECK(neverBackwards(1000) == 1000);
  CHECK(neverBackwards(999) == 1000);
  CHECK(neverBackwards(1000) == 1000);
  CHECK(neverBackwards(0x100000000ull) == 0x100000000ull);
  CHECK(neverBackwards(5) == 0x100000000ull);
}

}  // namespace

int main(int argc, char** argv) {
  int run = 0;
  for (const TestCase& test : registry()) {
    bool selected = argc < 2;
    for (int i = 1; i < argc; ++i) selected = selected || std::strcmp(argv[i], test.name) == 0;
    if (!selected) continue;
    const int before = g_failures;
    test.fn();
    ++run;
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", test.name);
  }
  std::printf("%d tests, %d failed checks\n", run, g_failures);
  return g_failures == 0 && run > 0 ? 0 : 1;
}
