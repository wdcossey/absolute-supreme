#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#include "test.hpp"

namespace test {

namespace {
int g_caseFailures = 0;
}

std::vector<Case>& registry() {
  static std::vector<Case> cases;
  return cases;
}

void reportFailure(const char* file, int line, const std::string& what) {
  ++g_caseFailures;
  std::fprintf(stderr, "    %s:%d: FAILED %s\n", file, line, what.c_str());
}

int failuresInCurrentCase() { return g_caseFailures; }

const std::string& gameDir() {
  static const std::string dir = [] {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&value, &len, "SUPREME_GAME_DIR") == 0 && value) {
      out = value;
      std::free(value);
    }
    return out;
#else
    const char* value = std::getenv("SUPREME_GAME_DIR");
    return std::string(value ? value : "");
#endif
  }();
  return dir;
}

}  // namespace test

int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int run = 0, failed = 0, skipped = 0;
  for (const test::Case& c : test::registry()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    const bool data = std::strstr(c.name, "[data]") != nullptr;
    if (data && test::gameDir().empty()) {
      ++skipped;
      continue;
    }
    ++run;
    test::g_caseFailures = 0;
    std::printf("%s\n", c.name);
    std::fflush(stdout);
    try {
      c.body();
    } catch (const test::RequireFailed&) {
    } catch (const std::exception& e) {
      test::reportFailure(__FILE__, __LINE__, std::string("exception: ") + e.what());
    }
    if (test::g_caseFailures) ++failed;
  }
  std::printf("\n%d test cases, %d failed, %d skipped (data tests need SUPREME_GAME_DIR)\n", run, failed, skipped);
  return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
