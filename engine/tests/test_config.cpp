#include "core/config.hpp"
#include "test.hpp"

using supreme::config::parse;
using supreme::config::ParseError;
using Kind = supreme::config::Value::Kind;

TEST_CASE("config: scalars and case-insensitive lookup") {
  auto root = parse(
      "Light_Class {\n"
      "  fog_start = 700;\n"
      "  Fog_End = 1.4e3;\n"
      "  shadow_map_file = \"data/levels/x/shadow.qua\";\n"
      "  light_config = Not_defined;\n"
      "  negative = -0.5;\n"
      "  plus = +3;\n"
      "};\n");
  const auto* light = root.segment("light_class");
  REQUIRE(light);
  CHECK(light->integer("FOG_START") == 700);
  CHECK(light->find("fog_start")->kind == Kind::Int);
  CHECK_NEAR(light->number("fog_end"), 1400.0, 1e-9);
  CHECK(light->find("fog_end")->kind == Kind::Float);
  CHECK(light->string("shadow_map_file") == "data/levels/x/shadow.qua");
  CHECK(light->find("shadow_map_file")->kind == Kind::String);
  CHECK(light->string("light_config") == "Not_defined");
  CHECK(light->find("light_config")->kind == Kind::Word);
  CHECK_NEAR(light->number("negative"), -0.5, 1e-12);
  CHECK(light->integer("plus") == 3);
  CHECK(light->number("missing", 42.0) == 42.0);
  CHECK(light->string("missing", "dflt") == "dflt");
}

TEST_CASE("config: nested lists (quaternions, vectors) and trailing commas") {
  auto root = parse("o { loc = {1.5, -2, 3}; quat = {1,{0,0.5,0}}; empty = {}; trail = {1,2,}; };");
  const auto* o = root.segment("o");
  REQUIRE(o);
  const auto* loc = o->find("loc");
  REQUIRE(loc);
  CHECK(loc->isList());
  CHECK(loc->list.size() == 3);
  CHECK_NEAR(loc->at(0), 1.5, 1e-12);
  CHECK_NEAR(loc->at(1), -2.0, 1e-12);
  CHECK_NEAR(loc->at(5, 9.0), 9.0, 1e-12);
  const auto* quat = o->find("quat");
  REQUIRE(quat);
  CHECK(quat->list.size() == 2);
  CHECK_NEAR(quat->list[0].number(), 1.0, 1e-12);
  CHECK(quat->list[1].list.size() == 3);
  CHECK_NEAR(quat->list[1].at(1), 0.5, 1e-12);
  CHECK(o->find("empty")->list.empty());
  CHECK(o->find("trail")->list.size() == 2);
}

TEST_CASE("config: repeated segments keep file order") {
  auto root = parse("Tree { loc = {1,0,0}; } Rock { } Tree { loc = {2,0,0}; };");
  auto trees = root.segments("tree");
  REQUIRE(trees.size() == 2);
  CHECK_NEAR(trees[0]->find("loc")->at(0), 1.0, 1e-12);
  CHECK_NEAR(trees[1]->find("loc")->at(0), 2.0, 1e-12);
  CHECK(root.segments().size() == 3);
  CHECK(root.segments()[1]->name == "Rock");
}

TEST_CASE("config: comments, unnamed segments, bare words, stray separators") {
  auto root = parse(
      "// leading comment\n"
      "a = 1; /* block\n comment */ b = 2;;\n"
      "{ material_name = \"skipped\"; };\n"
      "Text { Charasteristics More words }\n"
      "path = data\\levels\\x.txt;\n");
  CHECK(root.integer("a") == 1);
  CHECK(root.integer("b") == 2);
  auto all = root.segments();
  REQUIRE(all.size() == 2);
  CHECK(all[0]->name.empty());
  CHECK(all[0]->string("material_name") == "skipped");
  const auto* text = root.segment("Text");
  REQUIRE(text);
  CHECK(text->entries.size() == 3);
  CHECK(text->entries[0].key == "Charasteristics");
  CHECK(root.string("path") == "data\\levels\\x.txt");
}

TEST_CASE("config: words that only look numeric stay words") {
  auto root = parse("a = 12abc; b = 1.2.3; c = -; d = 0x10; e = 7;");
  CHECK(root.find("a")->kind == Kind::Word);
  CHECK(root.find("b")->kind == Kind::Word);
  CHECK(root.find("c")->kind == Kind::Word);
  CHECK(root.find("d")->kind == Kind::Word);
  CHECK(root.find("e")->kind == Kind::Int);
}

TEST_CASE("config: errors carry line numbers") {
  try {
    parse("a = 1;\nseg {\n b = 2;\n");
    CHECK(false);
  } catch (const ParseError& e) {
    CHECK(e.line == 4);
  }
  CHECK_THROWS(parse("a = 1; }"));
  CHECK_THROWS(parse("a = \"unterminated\n"));
  CHECK_THROWS(parse("= 3;"));
  CHECK_THROWS(parse("a = ;"));
  CHECK_THROWS(parse("/* never closed"));
}
