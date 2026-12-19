#pragma once
// A minimal test runner (no dependencies).
//
//   TEST_CASE("config: lists") { CHECK(x == 1); REQUIRE(ptr); CHECK_NEAR(a, b, 1e-6); }
//
// Run all:          supreme_tests
// Filter by name:   supreme_tests config        (substring match)
// Data tests: a name containing "[data]" needs a real game folder. They run when the environment
// variable SUPREME_GAME_DIR is set and are skipped otherwise (so CI stays data-free).
#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace test {

struct Case {
  const char* name;
  std::function<void()> body;
};

std::vector<Case>& registry();
void reportFailure(const char* file, int line, const std::string& what);
int failuresInCurrentCase();
// The game folder for [data] tests (from SUPREME_GAME_DIR); empty when unset.
const std::string& gameDir();

struct Registrar {
  Registrar(const char* name, std::function<void()> body) { registry().push_back({name, std::move(body)}); }
};

struct RequireFailed {};

}  // namespace test

#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT2(a, b)
#define TEST_CASE(name)                                                                \
  static void TEST_CONCAT(test_fn_, __LINE__)();                                       \
  static const test::Registrar TEST_CONCAT(test_reg_, __LINE__)(name, &TEST_CONCAT(test_fn_, __LINE__)); \
  static void TEST_CONCAT(test_fn_, __LINE__)()

#define CHECK(expr)                                                \
  do {                                                             \
    if (!(expr)) test::reportFailure(__FILE__, __LINE__, #expr);   \
  } while (0)

#define REQUIRE(expr)                                              \
  do {                                                             \
    if (!(expr)) {                                                 \
      test::reportFailure(__FILE__, __LINE__, "REQUIRE " #expr);   \
      throw test::RequireFailed{};                                 \
    }                                                              \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                              \
  do {                                                                                     \
    const double test_a_ = static_cast<double>(a), test_b_ = static_cast<double>(b);       \
    if (!(std::fabs(test_a_ - test_b_) <= (eps))) {                                        \
      std::ostringstream test_os_;                                                         \
      test_os_ << #a " ~= " #b " (" << test_a_ << " vs " << test_b_ << ")";                \
      test::reportFailure(__FILE__, __LINE__, test_os_.str());                             \
    }                                                                                      \
  } while (0)

#define CHECK_THROWS(expr)                                                         \
  do {                                                                             \
    bool test_threw_ = false;                                                      \
    try {                                                                          \
      (void)(expr);                                                                \
    } catch (...) {                                                                \
      test_threw_ = true;                                                          \
    }                                                                              \
    if (!test_threw_) test::reportFailure(__FILE__, __LINE__, "expected a throw: " #expr); \
  } while (0)

// Skips the rest of a [data] test when no game folder is configured.
#define REQUIRE_GAME_DIR()               \
  do {                                   \
    if (test::gameDir().empty()) return; \
  } while (0)
