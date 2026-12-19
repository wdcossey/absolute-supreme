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
    data\Anims\snow.hms                            rider animations
    data\Anims\gold.hms, silver.hms, pokaal.hms    podium animations
    data\MUSIC\*.adp                               race music (9 tracks)

WHAT'S IN HERE
  dinput.dll, ddraw.dll   dxwrapper loader stub (loads early; routes DirectX 7 rendering)
  dxwrapper.dll           DirectX 7 -> Direct3D 9 conversion and plugin loader
  dxwrapper.ini           its settings (fullscreen/borderless/windowed, anti-aliasing, vsync)
  Supreme.asi             the fixes: startup crash, widescreen, controller, no-CD, ...
  Supreme.ini             settings for Supreme.asi (every option is explained inside)

  Command-line options for one launch: Supreme.exe --help
  Problems: Supreme.log in the game folder says what was loaded and applied.

LICENCES
  dxwrapper (c) Elisha Riedlinger and contributors, zlib licence plus third-party components:
  see licenses\dxwrapper-License.txt.
