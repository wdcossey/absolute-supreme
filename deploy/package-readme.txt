Absolute Supreme {{VERSION}}
Fixes for Supreme Snowboarding (Housemarque, 1999; "Boarder Zone" in the US) on modern Windows.
None of the game's own files are changed or included.

INSTALL
  Copy everything in this zip into the game folder (the one with Supreme.exe), then start
  Supreme.exe as usual. No Visual C++ or DirectX redistributable is needed.

  The game should be a full install: Supreme.log warns if the medres texture sets are missing
  (then textures fall back to the blurrier lores set; copy the missing *.tga / *.jpg files from
  the CD's Data folder into the game's Data folder without overwriting anything).

  Updating: if you changed Supreme.ini or dxwrapper.ini, keep your copies and only replace
  the .dll and .asi files.

  Playing without the CD: copy these files from the disc into the same folders in the game
  folder (don't rename anything):
    data\Anims\snow.hms                            menu video
    data\Anims\gold.hms, silver.hms, pokaal.hms    podium videos
    data\MUSIC\*.adp                               race music (9 tracks)

WHAT'S IN HERE
  dinput.dll, ddraw.dll   dxwrapper loader stub (loads early; routes DirectX 7 rendering)
  dxwrapper.dll           DirectX 7 -> Direct3D 9 conversion and plugin loader
  dxwrapper.ini           its settings (fullscreen/borderless/windowed, anti-aliasing, vsync)
  Supreme.asi             the fixes: startup crash, widescreen, controller, no-CD, ...
  Supreme.ini             settings for Supreme.asi (every option is explained inside)
  optional\srDD_Vulkan.dll  experimental Vulkan renderer: draws the same scene as DirectX7, with
                          MSAA, anisotropic filtering, vsync options and an FPS overlay ([Renderer]
                          in Supreme.ini; F8 vsync, F9 overlay, F11 edges/wireframe, F12 screenshot).
                          To try it, copy it next to Supreme.exe and start with --renderer Vulkan
                          (or set Renderer = Vulkan in Supreme.ini). Leave it out for normal play.
  optional\srVP_Modern.dll  experimental vertex pipeline in SSE2, replacing the game's 1999 x87
                          one (srVP_*.dll). Mostly helps on Apple silicon (Rosetta). To try it,
                          copy it next to Supreme.exe; the game picks it up by itself, with any
                          renderer. srVP_Modern.log says what it did. Delete it to go back.

  Command-line options for one launch: Supreme.exe --help
  Problems: Supreme.log in the game folder says what was loaded and applied.

LICENCES
  dxwrapper (c) Elisha Riedlinger and contributors, zlib licence plus third-party components:
  see licenses\dxwrapper-License.txt.
  optional\srDD_Vulkan.dll is built with the Khronos Vulkan headers (c) The Khronos Group Inc.,
  Apache-2.0 or MIT: see licenses\Vulkan-Headers-MIT.txt.
