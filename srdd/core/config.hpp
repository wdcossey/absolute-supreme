// Renderer settings: the [Renderer] section of Supreme.ini, changed at run time by the hotkeys and,
// for the harness, by the srDDSetOption export. Process-wide (sr.dll has one device at a time).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace srdd {

enum class OverlayMode { Off, Fps, Graph, Stats };  // what the overlay shows (see overlay.hpp)

// Wireframe debug views: Edges draws the normal frame, then the same triangles again as thin lines on
// top; Wireframe draws the lines only.
enum class WireMode { Off, Edges, Wireframe };

// Debug views: Mips tints every texture by the mipmap level it is drawn with; Overdraw shows how often each
// pixel is drawn (brighter = more).
enum class DebugView { Off, Mips, Overdraw };

enum class VSync { On, Off, Mailbox, Game };  // FIFO, IMMEDIATE, MAILBOX, the game's swap interval

struct RendererConfig {
  uint32_t antiAliasing = 8;  // MSAA samples for the frame buffer: 0 (off), 2, 4, 8 (16 if the GPU has it); clamped to the device
  uint32_t anisotropy = 16;   // anisotropic filtering 0 (off) .. 16, clamped to the device; only where the game filters linearly
  VSync vsync = VSync::On;    // the game asks for swap interval 0 (uncapped), so the setting decides
  OverlayMode overlay = OverlayMode::Off;
  bool foreground = true;     // openWindow activates the game window (DirectInput and the hotkeys need it)
  bool hotkeys = true;        // F8 / F9 / F11 / F12 while the game window has the focus
  WireMode wireframe = WireMode::Off;  // debug views (need the GPU's non-solid fill modes)
  DebugView debugView = DebugView::Off;
  float gamma = 1.0f;         // brightness of the presented image: colour ^ (1 / gamma); 1 = as the game drew it
  bool fpu24 = true;          // createContext sets the x87 to 24-bit precision, as Direct3D 7 does (#56); false = keep
};

// The settings in use. Read from Supreme.ini on first use.
RendererConfig& config();

// Sets one key (case-insensitive, as in Supreme.ini). False with a message for an unknown key or a bad
// value; the setting is then left as it was.
bool applyConfigValue(RendererConfig& config, const std::string& key, const std::string& value, std::string& error);

// One line for the log: "AntiAliasing 8, ...".
std::string describeConfig(const RendererConfig& config);

// The settings srDD reads, in the order they are documented.
extern const char* const kConfigKeys[];
extern const size_t kConfigKeyCount;

// Reads [Renderer] from the ini at iniPath (missing keys keep their value), then, if useEnvironment,
// SRDD_<KEY> environment variables (SRDD_ANTIALIASING=4), which win. A refused value is ignored (the
// one before it stays). Every value that was set or refused is described in messages.
void loadConfigFrom(RendererConfig& config, const wchar_t* iniPath, bool useEnvironment, std::vector<std::string>& messages);
// Once per process, before the first device: Supreme.ini next to the exe, then the environment.
void loadConfig();

const char* vsyncName(VSync vsync);  // "on", "off", "mailbox", "game"
const char* overlayName(OverlayMode mode);  // "off", "fps", "graph", "stats"
const char* wireName(WireMode mode);        // "off", "edges", "wireframe"
const char* debugViewName(DebugView view);  // "off", "mips", "overdraw"

}  // namespace srdd
