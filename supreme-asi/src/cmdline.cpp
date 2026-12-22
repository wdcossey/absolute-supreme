#include "cmdline.hpp"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <functional>

#include "file_redirect.hpp"
#include "replay.hpp"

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

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> parts;
  size_t start = 0;
  for (size_t pos; (pos = s.find(sep, start)) != std::string::npos; start = pos + 1) parts.push_back(s.substr(start, pos - start));
  parts.push_back(s.substr(start));
  return parts;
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

// The game only opens modes the monitor lists; anything else silently becomes 640x480.
bool displayModeAvailable(unsigned width, unsigned height) {
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &mode); ++i) {
    if (mode.dmPelsWidth == width && mode.dmPelsHeight == height && mode.dmBitsPerPel == 32) return true;
  }
  return false;
}

struct Flag {
  const char* name;
  bool takesValue;
  const char* help;
  std::function<bool(LaunchOptions&, const std::string&)> apply;
  bool optionalValue = false;  // value may be omitted (next argument starts with '-')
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
         if (x == std::string::npos || x > 5 || v.size() - x - 1 > 5 || !isNumber(v.substr(0, x)) ||
             !isNumber(v.substr(x + 1)))
           return false;
         set(o, kRdConfig, "width", v.substr(0, x));
         set(o, kRdConfig, "height", v.substr(x + 1));
         if (!displayModeAvailable(std::stoul(v.substr(0, x)), std::stoul(v.substr(x + 1)))) {
           o.warnings.push_back("--res " + v + " is not a mode your display offers; the game will fall back to 640x480");
         }
         return true;
       }},
      {"--renderer", true, "--renderer NAME        DirectX7, DirectX6, OpenGL, Glide3x, Software2, Vulkan or DirectX9 (= D3D9)",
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
      {"--play", true, "--play [TRACK]         Skip the menus and start riding (the game's -p mode).\n"
                       "                       TRACK: practice (default), ENV/LEVEL or ENV/TYPE/LEVEL,\n"
                       "                       e.g. alpine/easy, village/hard, forest/halfpipe/easy",
       [](LaunchOptions& o, const std::string& v) {
         o.play.enabled = o.play.viaFlag = true;
         if (v.empty() || lower(v) == "practice") return true;
         std::string spec = v;
         std::replace(spec.begin(), spec.end(), '\\', '/');
         const auto parts = split(spec, '/');
         if (std::any_of(parts.begin(), parts.end(), [](const std::string& p) { return p.empty(); })) return false;
         if (parts.size() == 2) {
           o.play.env = parts[0], o.play.type = "Tracks", o.play.level = parts[1];
         } else if (parts.size() == 3) {
           o.play.env = parts[0], o.play.type = parts[1], o.play.level = parts[2];
         } else {
           return false;
         }
         return true;
       },
       true},
      {"--time", true, "--time T               Time of day for --play / -p: day, cloudy, sunset or night",
       [](LaunchOptions& o, const std::string& v) {
         const std::string t = lower(v);
         if (t != "day" && t != "cloudy" && t != "sunset" && t != "night") return false;
         return o.play.time = t, true;
       }},
      {"--rivals", true, "--rivals N             AI riders in --play / -p (0-3, --play default 0). Some tracks can\n"
                         "                       stop with 'AI_Player.cpp path_ != 0' when a rival finds no AI path",
       [](LaunchOptions& o, const std::string& v) {
         if (!isNumber(v) || v.size() > 1 || v[0] > '3') return false;
         return o.play.rivals = v[0] - '0', true;
       }},
      {"--benchmark", true, "--benchmark [REPLAY]   The game's benchmark (implies --play; writes benchmark.txt). Without\n"
                            "                       REPLAY it measures a live run (different every time); with one, the\n"
                            "                       same frames every run: last, guide or 0-4 (the --play track's Guide.dat /\n"
                            "                       Replay_N.dat) or a replay file, e.g.\n"
                            "                       Data/Levels/Village/Tracks/Easy/replays/Replay_0.dat (its track is used)",
       [](LaunchOptions& o, const std::string& v) {
         o.benchmark = true;
         o.play.enabled = o.play.viaFlag = true;
         set(o, kDetailConfig, "benchmark_mode", "1");
         if (v.empty()) return true;
         const replay::Spec spec = replay::parseSpec(v);
         if (spec.kind == replay::Spec::Kind::None) return false;
         o.benchmarkReplay = v;
         if (spec.kind == replay::Spec::Kind::Path && o.play.env.empty()) {
           replay::trackFromPath(spec.path, o.play.env, o.play.type, o.play.level);
         }
         return true;
       },
       true},
      {"--replay", true, "--replay WHAT          Start in a replay (implies --play): last (the newest one saved),\n"
                         "                       guide or 0-4 (of the --play track), or a replay file, e.g.\n"
                         "                       Replays/Village/Tracks/Easy/20261224-201500.dat (its track is used)",
       [](LaunchOptions& o, const std::string& v) {
         const replay::Spec spec = replay::parseSpec(v);
         if (spec.kind == replay::Spec::Kind::None) return false;
         o.play.enabled = o.play.viaFlag = true;
         o.replay = v;
         if (spec.kind == replay::Spec::Kind::Path && o.play.env.empty()) {
           replay::trackFromPath(spec.path, o.play.env, o.play.type, o.play.level);
         }
         return true;
       }},
      {"--file", true, "--file PATH:KEY=VALUE  Override any key in any config file, e.g.\n"
                       "                       --file Data/Detail_Config.txt:player_shadow=0\n"
                       "                       KEY changes the key everywhere in the file; BLOCK.KEY only inside\n"
                       "                       blocks named BLOCK (OUTER.INNER.KEY for nested ones), e.g.\n"
                       "                       --file Data/General/ingamecamera.txt:in_game_camera.min_height=1",
       [](LaunchOptions& o, const std::string& v) {
         // The key ends at the first '=' and starts after the last ':' before it, so paths and
         // values may contain dots and values may contain ':' and '='.
         const auto eq = v.find('=');
         const auto colon = eq == std::string::npos ? std::string::npos : v.rfind(':', eq);
         if (colon == std::string::npos || colon == 0 || eq == colon + 1) return false;
         const std::string key = v.substr(colon + 1, eq - colon - 1);
         if (!files::parseScopedKey(key).valid) return false;
         const std::string path = normalisePath(v.substr(0, colon));
         o.files[path].keys[key] = v.substr(eq + 1);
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
         // [Renderer] belongs to our srDD driver, which reads Supreme.ini from disk itself; hand it
         // the override as SRDD_<KEY> (the driver lets these environment variables win).
         if (lower(v.substr(0, dot)) == "renderer") {
           std::string name = "SRDD_" + v.substr(dot + 1, eq - dot - 1);
           for (char& c : name) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
           SetEnvironmentVariableA(name.c_str(), v.substr(eq + 1).c_str());
         }
         return true;
       }},
      {"--fps", false, "--fps                  Vulkan / D3D9 renderer: show the FPS counter (same as --overlay fps; F9 cycles it)",
       [](LaunchOptions& o, const std::string&) {
         o.ini["renderer.overlay"] = "fps";
         o.applied.push_back("Supreme.ini: Renderer.Overlay=fps");
         SetEnvironmentVariableA("SRDD_OVERLAY", "fps");
         return true;
       }},
      {"--overlay", true, "--overlay MODE         Vulkan / D3D9 renderer overlay: off, fps, graph (fps + frame times) or stats",
       [](LaunchOptions& o, const std::string& v) {
         const std::string mode = lower(v);
         if (mode != "off" && mode != "fps" && mode != "graph" && mode != "stats") return false;
         o.ini["renderer.overlay"] = mode;
         o.applied.push_back("Supreme.ini: Renderer.Overlay=" + mode);
         SetEnvironmentVariableA("SRDD_OVERLAY", mode.c_str());
         return true;
       }},
      {"--profile", false, "--profile              Log where the game thread spends its time (Supreme.log, every 10 s)",
       [](LaunchOptions& o, const std::string&) { return o.ini["general.profile"] = "1", true; }},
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
      "The game's own developer flag -p also works (it must come first); --play adds it for you.";
  return text;
}

LaunchOptions parseCommandLine() {
  int argc = 0;
  LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argvW) return {};

  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(narrow(argvW[i]));
  LocalFree(argvW);
  return parseArguments(args);
}

LaunchOptions parseArguments(const std::vector<std::string>& args) {
  LaunchOptions options;
  for (size_t i = 0; i < args.size(); ++i) {
    std::string arg = args[i];
    if (arg.rfind("--", 0) != 0) {
      // Not ours. The game honours -p only as the very first argument.
      if (i == 0 && (arg == "-p" || arg == "-P")) options.play.enabled = true;
      continue;
    }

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
    if (it->takesValue && !inlineValue && it->optionalValue &&
        (i + 1 >= args.size() || args[i + 1].rfind("-", 0) == 0)) {
      // optional value omitted
    } else if (it->takesValue && !inlineValue) {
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
