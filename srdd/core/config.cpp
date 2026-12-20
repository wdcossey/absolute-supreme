#include "config.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "log.hpp"

namespace srdd {
namespace {

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}

// A whole decimal number, nothing else (an ini comment after the value is cut before this).
bool parseNumber(const std::string& s, long& out) {
  if (s.empty() || s.size() > 9) return false;
  for (char c : s) {
    if (!isdigit(static_cast<unsigned char>(c))) return false;
  }
  out = strtol(s.c_str(), nullptr, 10);
  return true;
}

}  // namespace

RendererConfig& config() {
  static RendererConfig settings;
  return settings;
}

bool applyConfigValue(RendererConfig& c, const std::string& keyIn, const std::string& valueIn, std::string& error) {
  const std::string key = lower(trim(keyIn));
  std::string value = trim(valueIn);
  if (const size_t semicolon = value.find(';'); semicolon != std::string::npos) value = trim(value.substr(0, semicolon));
  const std::string v = lower(value);
  long n = 0;
  if (key == "antialiasing") {
    if (v == "off" || v == "no" || v == "false") n = 0;
    else if (!parseNumber(v, n) || (n != 0 && n != 1 && n != 2 && n != 4 && n != 8 && n != 16)) {
      error = "AntiAliasing = \"" + value + "\": use 0 (off), 2, 4 or 8";
      return false;
    }
    c.antiAliasing = n <= 1 ? 0 : static_cast<uint32_t>(n);
    return true;
  }
  if (key == "anisotropicfiltering") {
    if (v == "off" || v == "no" || v == "false") n = 0;
    else if (!parseNumber(v, n) || n > 16) {
      error = "AnisotropicFiltering = \"" + value + "\": use 0 (off) to 16";
      return false;
    }
    c.anisotropy = n <= 1 ? 0 : static_cast<uint32_t>(n);
    return true;
  }
  error = "unknown setting \"" + trim(keyIn) + "\"";
  return false;
}

std::string describeConfig(const RendererConfig& c) {
  char text[256];
  snprintf(text, sizeof(text), "AntiAliasing %u, AnisotropicFiltering %u", c.antiAliasing, c.anisotropy);
  return text;
}

}  // namespace srdd
