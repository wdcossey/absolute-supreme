#include "config.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <windows.h>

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

const char* const kConfigKeys[] = {"AntiAliasing", "AnisotropicFiltering", "VSync", "Overlay", "Wireframe", "DebugView", "Gamma", "Foreground", "Hotkeys", "FpuPrecision"};
const size_t kConfigKeyCount = sizeof(kConfigKeys) / sizeof(kConfigKeys[0]);

void loadConfigFrom(RendererConfig& c, const wchar_t* iniPath, bool useEnvironment, std::vector<std::string>& messages) {
  auto apply = [&](const char* key, const std::string& value, const std::string& from) {
    std::string error;
    if (applyConfigValue(c, key, value, error)) {
      messages.push_back(std::string(key) + " = " + trim(value) + " (" + from + ")");
    } else {
      messages.push_back("WARNING: " + error + " (" + from + "); ignored");
    }
  };
  for (size_t i = 0; i < kConfigKeyCount; ++i) {
    const char* key = kConfigKeys[i];
    if (iniPath) {
      wchar_t wideKey[64] = {}, buffer[256] = {};
      MultiByteToWideChar(CP_ACP, 0, key, -1, wideKey, 64);
      // A sentinel default tells a missing key from an empty one.
      GetPrivateProfileStringW(L"Renderer", wideKey, L"\x1f", buffer, 256, iniPath);
      if (wcscmp(buffer, L"\x1f") != 0) {
        char narrow[256] = {};
        WideCharToMultiByte(CP_ACP, 0, buffer, -1, narrow, sizeof(narrow), nullptr, nullptr);
        apply(key, narrow, "Supreme.ini");
      }
    }
    if (useEnvironment) {
      char name[64] = "SRDD_", buffer[256] = {};
      for (size_t j = 0; key[j] && j + 6 < sizeof(name); ++j) name[5 + j] = static_cast<char>(toupper(static_cast<unsigned char>(key[j])));
      const DWORD n = GetEnvironmentVariableA(name, buffer, sizeof(buffer));
      if (n > 0 && n < sizeof(buffer)) apply(key, buffer, name);
    }
  }
}

void loadConfig() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  wchar_t path[MAX_PATH] = {};
  const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
  if (wchar_t* slash = n ? wcsrchr(path, L'\\') : nullptr) {
    wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - path), L"Supreme.ini");
  } else {
    path[0] = 0;
  }
  std::vector<std::string> messages;
  loadConfigFrom(config(), path[0] ? path : nullptr, true, messages);
  for (const std::string& m : messages) VLOG("settings: %s", m.c_str());
  VLOG("settings: %s", describeConfig(config()).c_str());
}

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
    if (v == "1" || v == "on" || v == "yes" || v == "true" || v == "wireframe") c.wireframe = WireMode::Wireframe;
    else if (v == "edges") c.wireframe = WireMode::Edges;
    else if (v == "0" || v == "off" || v == "no" || v == "false") c.wireframe = WireMode::Off;
    else {
      error = "Wireframe = \"" + value + "\": use off (0), edges or wireframe (1)";
      return false;
    }
    return true;
  }
  if (key == "debugview") {
    if (v == "off" || v == "0" || v == "no" || v == "false") c.debugView = DebugView::Off;
    else if (v == "mips") c.debugView = DebugView::Mips;
    else if (v == "overdraw") c.debugView = DebugView::Overdraw;
    else {
      error = "DebugView = \"" + value + "\": use off, mips or overdraw";
      return false;
    }
    return true;
  }
  if (key == "gamma") {
    char* end = nullptr;
    const double g = strtod(v.c_str(), &end);
    if (v.empty() || *end || !(g >= 0.5 && g <= 3.0)) {  // the negated form also refuses "nan"
      error = "Gamma = \"" + value + "\": use 0.5 to 3.0 (1.0 = unchanged, higher = brighter)";
      return false;
    }
    c.gamma = static_cast<float>(g);
    return true;
  }
  if (key == "hotkeys") {
    if (v == "1" || v == "on" || v == "yes" || v == "true") c.hotkeys = true;
    else if (v == "0" || v == "off" || v == "no" || v == "false") c.hotkeys = false;
    else {
      error = "Hotkeys = \"" + value + "\": use 0 or 1";
      return false;
    }
    return true;
  }
  if (key == "foreground") {
    if (v == "1" || v == "on" || v == "yes" || v == "true") c.foreground = true;
    else if (v == "0" || v == "off" || v == "no" || v == "false") c.foreground = false;
    else {
      error = "Foreground = \"" + value + "\": use 0 or 1";
      return false;
    }
    return true;
  }
  if (key == "fpuprecision") {
    if (v == "24") c.fpu24 = true;
    else if (v == "keep" || v == "game") c.fpu24 = false;
    else {
      error = "FpuPrecision = \"" + value + "\": use 24 or keep";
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

const char* wireName(WireMode m) {
  switch (m) {
    case WireMode::Edges: return "edges";
    case WireMode::Wireframe: return "wireframe";
    default: return "off";
  }
}

const char* debugViewName(DebugView view) {
  switch (view) {
    case DebugView::Mips: return "mips";
    case DebugView::Overdraw: return "overdraw";
    default: return "off";
  }
}

std::string describeConfig(const RendererConfig& c) {
  char text[256];
  snprintf(text, sizeof(text), "AntiAliasing %u, AnisotropicFiltering %u, VSync %s, Overlay %s, Wireframe %s, DebugView %s, Gamma %.2f, FpuPrecision %s",
           c.antiAliasing, c.anisotropy, vsyncName(c.vsync), overlayName(c.overlay), wireName(c.wireframe),
           debugViewName(c.debugView), c.gamma, c.fpu24 ? "24" : "keep");
  return text;
}

}  // namespace srdd
