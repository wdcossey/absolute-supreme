#include "cmdline.hpp"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <functional>

namespace supreme {
namespace {

constexpr const char* kRdConfig = "rd_config.txt";
constexpr const char* kDetailConfig = "data/detail_config.txt";
constexpr const char* kSoundConfig = "data/sound_config.txt";
constexpr const char* kIntroConfig = "saved_data/intro_cfg.txt";
constexpr const char* kLanguage = "saved_data/language.txt";

std::string narrow(const wchar_t* text) {
  int size = WideCharToMultiByte(CP_ACP, 0, text, -1, nullptr, 0, nullptr, nullptr);
  std::string out(size > 0 ? size - 1 : 0, '\0');
  if (size > 1) WideCharToMultiByte(CP_ACP, 0, text, -1, out.data(), size, nullptr, nullptr);
  return out;
}

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string normalisePath(std::string path) {
  std::replace(path.begin(), path.end(), '\\', '/');
  while (!path.empty() && path.front() == '/') path.erase(path.begin());
  return lower(path);
}

bool parseBool(const std::string& value, bool& out) {
  const std::string v = lower(value);
  if (v == "on" || v == "1" || v == "true" || v == "yes") return out = true, true;
  if (v == "off" || v == "0" || v == "false" || v == "no") return out = false, true;
  return false;
}

bool isNumber(const std::string& s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

struct Flag {
  const char* name;
  bool takesValue;
  const char* help;
  std::function<bool(LaunchOptions&, const std::string&)> apply;
};

void set(LaunchOptions& o, const char* file, const std::string& key, const std::string& value) {
  o.files[file].keys[key] = value;
  o.applied.push_back(std::string(file) + ": " + key + " = " + value);
}

const std::vector<Flag>& flags() {
  static const std::vector<Flag> table = {
      {"--res", true, "--res WxH              Game resolution, e.g. --res 1920x1080 (dxwrapper scales it to your screen)",
       [](LaunchOptions& o, const std::string& v) {
         const auto x = lower(v).find('x');
         if (x == std::string::npos || !isNumber(v.substr(0, x)) || !isNumber(v.substr(x + 1))) return false;
         set(o, kRdConfig, "width", v.substr(0, x));
         set(o, kRdConfig, "height", v.substr(x + 1));
         return true;
       }},
      {"--renderer", true, "--renderer NAME        DirectX7, DirectX6, OpenGL, Glide3x or Software2",
       [](LaunchOptions& o, const std::string& v) { return set(o, kRdConfig, "api_name", "\"" + v + "\""), true; }},
      {"--card", true, "--card N               Render device number (card_id)",
       [](LaunchOptions& o, const std::string& v) { return isNumber(v) && (set(o, kRdConfig, "card_id", v), true); }},
      {"--intro", true, "--intro on|off         Play the intro video",
       [](LaunchOptions& o, const std::string& v) {
         bool b;
         return parseBool(v, b) && (set(o, kIntroConfig, "play_intro", b ? "1" : "0"), true);
       }},
      {"--sound", true, "--sound on|off         Sound system",
       [](LaunchOptions& o, const std::string& v) {
         bool b;
         return parseBool(v, b) && (set(o, kSoundConfig, "enable_sound_system", b ? "1" : "0"), true);
       }},
      {"--music", true, "--music on|off         Music",
       [](LaunchOptions& o, const std::string& v) {
         bool b;
         return parseBool(v, b) && (set(o, kSoundConfig, "enable_music", b ? "1" : "0"), true);
       }},
      {"--lang", true, "--lang NAME            English, French, German or Finnish",
       [](LaunchOptions& o, const std::string& v) {
         auto& f = o.files[kLanguage];
         f.replaceWhole = true;
         f.content = v;
         o.applied.push_back(std::string(kLanguage) + " = " + v);
         return true;
       }},
      {"--render-distance", true, "--render-distance N    visibility_cube_width (default 300)",
       [](LaunchOptions& o, const std::string& v) {
         return isNumber(v) && (set(o, kDetailConfig, "visibility_cube_width", v), true);
       }},
      {"--ground-detail", true, "--ground-detail N      ground_detail (default 3)",
       [](LaunchOptions& o, const std::string& v) {
         return isNumber(v) && (set(o, kDetailConfig, "ground_detail", v), true);
       }},
      {"--file", true, "--file PATH:KEY=VALUE  Override any key in any config file, e.g.\n"
                       "                       --file Data/Detail_Config.txt:player_shadow=0",
       [](LaunchOptions& o, const std::string& v) {
         const auto colon = v.rfind(':');
         const auto eq = v.find('=', colon == std::string::npos ? 0 : colon);
         if (colon == std::string::npos || eq == std::string::npos || colon == 0 || eq == colon + 1) return false;
         const std::string path = normalisePath(v.substr(0, colon));
         o.files[path].keys[v.substr(colon + 1, eq - colon - 1)] = v.substr(eq + 1);
         o.applied.push_back(path + ": " + v.substr(colon + 1));
         return true;
       }},
      {"--set", true, "--set SECTION.KEY=VAL  Override a Supreme.ini setting, e.g. --set DirectInput.DeviceFilter=all",
       [](LaunchOptions& o, const std::string& v) {
         const auto dot = v.find('.');
         const auto eq = v.find('=');
         if (dot == std::string::npos || eq == std::string::npos || dot > eq) return false;
         o.ini[lower(v.substr(0, eq))] = v.substr(eq + 1);
         o.applied.push_back("Supreme.ini: " + v);
         return true;
       }},
      {"--log", false, "--log / --no-log       Write Supreme.log",
       [](LaunchOptions& o, const std::string&) { return o.ini["general.enablelog"] = "1", true; }},
      {"--no-log", false, nullptr,
       [](LaunchOptions& o, const std::string&) { return o.ini["general.enablelog"] = "0", true; }},
      {"--engine-log", false, "--engine-log           Enable the Housemarque engine log (HMGEHLOG.TXT)",
       [](LaunchOptions& o, const std::string&) { return o.ini["general.enginelog"] = "1", true; }},
      {"--config", false, "--config               Show the original Startup Options dialog",
       [](LaunchOptions& o, const std::string&) { return o.showConfigDialog = true, true; }},
      {"--help", false, "--help                 Show this help",
       [](LaunchOptions& o, const std::string&) { return o.help = true, true; }},
  };
  return table;
}

}  // namespace

std::string usageText() {
  std::string text =
      "Supreme.asi command-line options\n"
      "(settings apply to this launch only; your config files are not changed)\n\n";
  for (const auto& flag : flags()) {
    if (flag.help) text += std::string(flag.help) + "\n";
  }
  text +=
      "\nValues can also be written as --flag=value.\n"
      "Windowed / borderless mode: set EnableWindowMode / FullscreenWindowMode in dxwrapper.ini\n"
      "(the game's DirectX 7 renderer always runs exclusive fullscreen).\n"
      "The game's own developer flag -p (instant practice race) still works if it comes first.";
  return text;
}

LaunchOptions parseCommandLine() {
  LaunchOptions options;
  int argc = 0;
  LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argvW) return options;

  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(narrow(argvW[i]));
  LocalFree(argvW);

  for (size_t i = 0; i < args.size(); ++i) {
    std::string arg = args[i];
    if (arg.rfind("--", 0) != 0) continue;  // not ours (e.g. the game's -p)

    std::string value;
    bool inlineValue = false;
    if (const auto eq = arg.find('='); eq != std::string::npos) {
      value = arg.substr(eq + 1);
      arg = arg.substr(0, eq);
      inlineValue = true;
    }

    const std::string name = lower(arg);
    const auto it = std::find_if(flags().begin(), flags().end(), [&](const Flag& f) { return name == f.name; });
    if (it == flags().end()) {
      options.warnings.push_back("unknown option " + arg);
      continue;
    }
    if (it->takesValue && !inlineValue) {
      if (i + 1 >= args.size()) {
        options.warnings.push_back(arg + " needs a value");
        continue;
      }
      value = args[++i];
    }
    if (!it->apply(options, value)) options.warnings.push_back("bad value for " + arg + ": " + value);
  }
  return options;
}

}  // namespace supreme
