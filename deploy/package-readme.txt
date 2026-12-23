Absolute Supreme {{VERSION}}
Fixes for Supreme Snowboarding (Housemarque, 1999; "Boarder Zone" in the US) on modern Windows.
None of the game's own files are changed or included.

{{#zip}}
INSTALL
  Copy everything in this zip into the game folder (the one with Supreme.exe), then start
  Supreme.exe as usual. No Visual C++ or DirectX redistributable is needed.
{{/zip}}
{{#setup}}
INSTALLING
  You need the game installed from your CD, with the 1.035 update. Setup asks for the game folder (the
  one with Supreme.exe) and adds its files there. Then start Supreme.exe as usual. No Visual C++ or
  DirectX redistributable is needed.
{{/setup}}

  The game should be a full install: Supreme.log warns if the medres texture sets are missing
  (then textures fall back to the blurrier lores set; copy the missing *.tga / *.jpg files from
  the CD's Data folder into the game's Data folder without overwriting anything).

{{#zip}}
  Updating: if you changed Supreme.ini, keep your copy and only replace the .dll and .asi files.
  Coming from a version with dxwrapper: delete ddraw.dll, dxwrapper.dll and dxwrapper.ini, and set
  Renderer = Vulkan in Supreme.ini.
{{/zip}}
{{#setup}}
  Updating: run the new setup over the old version. Your Supreme.ini is kept. Coming from a version
  with dxwrapper, setup removes ddraw.dll and dxwrapper.dll, and changes Renderer = DirectX7 to Vulkan.

  Uninstalling: Absolute Supreme in Windows' Installed apps. It removes what setup added and our logs;
  the game stays as it was.
{{/setup}}

  Playing without the CD: copy these files from the disc into the same folders in the game
  folder (don't rename anything):
    data\Anims\snow.hms                            menu video
    data\Anims\gold.hms, silver.hms, pokaal.hms    podium videos
    data\MUSIC\*.adp                               race music (9 tracks)

{{#zip}}
WHAT'S IN HERE
{{/zip}}
{{#setup}}
WHAT IT ADDS
{{/setup}}
  dinput.dll              loads Supreme.asi when the game starts; passes DirectInput on to Windows
  Supreme.asi             the fixes: startup crash, widescreen, controller, no-CD, ...
  Supreme.ini             settings for Supreme.asi (every option is explained inside)
  srDD_Vulkan.dll         Vulkan renderer (default): draws the game's scene with MSAA, anisotropic
                          filtering, vsync options and an FPS overlay ([Renderer] in Supreme.ini;
                          F8 vsync, F9 overlay, F11 edges/wireframe, F12 screenshot).
  srDD_D3D9.dll           the same renderer on Direct3D 9, with the same settings and keys, used
                          by itself where Vulkan does not work. To choose it: Renderer = D3D9 in
                          Supreme.ini, or --renderer D3D9 (DirectX9 works as the name too).
  srVP_Modern.dll         vertex pipeline in SSE2, replacing the game's 1999 x87 one (srVP_*.dll).
                          The game picks it up by itself, with any renderer; it helps most on
                          Apple silicon (Rosetta). srVP_Modern.log says what it did. Delete it to
                          go back to the original.

  Command-line options for one launch: Supreme.exe --help
  Problems: Supreme.log in the game folder says what was loaded and applied.

LICENCES
  Absolute Supreme is MIT licensed: see licenses\Absolute-Supreme-LICENSE.txt. It contains none of
  the game's files; Supreme Snowboarding belongs to its rights holders.
  Passing these files on, also as part of something else? The licence requires the copyright notice
  and licence text to go with every copy: keep the licenses folder. Please also credit Absolute
  Supreme and link to https://github.com/wdcossey/absolute-supreme
  srDD_Vulkan.dll is built with the Khronos Vulkan headers (c) The Khronos Group Inc.,
  Apache-2.0 or MIT: see licenses\Vulkan-Headers-MIT.txt.
