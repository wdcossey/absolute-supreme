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
  if (key == "vsync") {
    if (v == "on" || v == "1" || v == "yes" || v == "true" || v == "fifo") c.vsync = VSync::On;
    else if (v == "off" || v == "0" || v == "no" || v == "false" || v == "immediate") c.vsync = VSync::Off;
    else if (v == "mailbox") c.vsync = VSync::Mailbox;
    else if (v == "game") c.vsync = VSync::Game;
    else {
      error = "VSync = \"" + value + "\": use on, off, mailbox or game";
      return false;
    }
    return true;
  }
  if (key == "overlay") {
    if (v == "off" || v == "0" || v == "no" || v == "false") c.overlay = OverlayMode::Off;
    else if (v == "fps" || v == "1" || v == "on" || v == "yes" || v == "true") c.overlay = OverlayMode::Fps;
    else if (v == "graph") c.overlay = OverlayMode::Graph;
    else if (v == "stats") c.overlay = OverlayMode::Stats;
    else {
      error = "Overlay = \"" + value + "\": use off, fps, graph or stats";
      return false;
    }
    return true;
  }
  if (key == "wireframe") {
    if (v == "1" || v == "on" || v == "yes" || v == "true") c.wireframe = true;
    else if (v == "0" || v == "off" || v == "no" || v == "false") c.wireframe = false;
    else {
      error = "Wireframe = \"" + value + "\": use 0 or 1";
      return false;
    }
    return true;
  }
  error = "unknown setting \"" + trim(keyIn) + "\"";
  return false;
}

const char* vsyncName(VSync v) {
  switch (v) {
    case VSync::Off: return "off";
    case VSync::Mailbox: return "mailbox";
    case VSync::Game: return "game";
    default: return "on";
  }
}

const char* overlayName(OverlayMode m) {
  switch (m) {
    case OverlayMode::Fps: return "fps";
    case OverlayMode::Graph: return "graph";
    case OverlayMode::Stats: return "stats";
    default: return "off";
  }
}

std::string describeConfig(const RendererConfig& c) {
  char text[256];
  snprintf(text, sizeof(text), "AntiAliasing %u, AnisotropicFiltering %u, VSync %s, Overlay %s, Wireframe %d", c.antiAliasing,
           c.anisotropy, vsyncName(c.vsync), overlayName(c.overlay), c.wireframe ? 1 : 0);
  return text;
}

}  // namespace srdd
