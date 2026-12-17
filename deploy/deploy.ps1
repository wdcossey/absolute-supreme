param(
  [Parameter(Mandatory)] [string]$GameDir,
  [string]$DxWrapperBin = "$PSScriptRoot\..\dxwrapper\bin\Release",
  [string]$AsiBuild = "$PSScriptRoot\..\supreme-asi\build\Release",
  [switch]$Force
)
# Installs dxwrapper + Supreme.asi into a Supreme Snowboarding folder. See deploy/README.md.
$ErrorActionPreference = 'Stop'
if (-not (Test-Path "$GameDir\Supreme.exe")) { throw "Supreme.exe not found in $GameDir" }
if (Get-Process Supreme -ErrorAction SilentlyContinue) { throw "Close the game first" }

$copies = @(
  @{ From = "$DxWrapperBin\stub.dll";      To = 'dinput.dll' },
  @{ From = "$DxWrapperBin\stub.dll";      To = 'ddraw.dll' },
  @{ From = "$DxWrapperBin\dxwrapper.dll"; To = 'dxwrapper.dll' },
  @{ From = "$AsiBuild\Supreme.asi";       To = 'Supreme.asi' }
)
$settings = @(
  @{ From = "$PSScriptRoot\dxwrapper.ini";               To = 'dxwrapper.ini' },
  @{ From = "$PSScriptRoot\..\supreme-asi\Supreme.ini";  To = 'Supreme.ini' }
)

foreach ($c in $copies) {
  if (-not (Test-Path $c.From)) { throw "Missing $($c.From) - build first" }
  Copy-Item $c.From (Join-Path $GameDir $c.To) -Force
  "copied    $($c.To)"
}
foreach ($s in $settings) {
  $dest = Join-Path $GameDir $s.To
  if ((Test-Path $dest) -and -not $Force) { "kept      $($s.To) (use -Force to overwrite)"; continue }
  Copy-Item $s.From $dest -Force
  "copied    $($s.To)"
}
