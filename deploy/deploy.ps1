param(
  [Parameter(Mandatory)] [string]$GameDir,
  # The four projects' build output; the default is build\Release in each project's folder.
  [string]$LoaderBuild, [string]$AsiBuild, [string]$RendererBuild, [string]$VpBuild,
  [switch]$Force
)
# Installs the loader, Supreme.asi and our renderers into a Supreme Snowboarding folder. See deploy/README.md.
$ErrorActionPreference = 'Stop'
# Not as parameter defaults: Windows PowerShell 5.1 has no $PSScriptRoot there when a parameter is mandatory.
if (-not $LoaderBuild) { $LoaderBuild = "$PSScriptRoot\..\loader\build\Release" }
if (-not $AsiBuild) { $AsiBuild = "$PSScriptRoot\..\supreme-asi\build\Release" }
if (-not $RendererBuild) { $RendererBuild = "$PSScriptRoot\..\srdd\build\Release" }
if (-not $VpBuild) { $VpBuild = "$PSScriptRoot\..\srvp\build\Release" }
if (-not (Test-Path "$GameDir\Supreme.exe")) { throw "Supreme.exe not found in $GameDir" }
if (Get-Process Supreme -ErrorAction SilentlyContinue) { throw "Close the game first" }

$copies = @(
  @{ From = "$LoaderBuild\dinput.dll";        To = 'dinput.dll' },
  @{ From = "$AsiBuild\Supreme.asi";          To = 'Supreme.asi' },
  @{ From = "$RendererBuild\srDD_Vulkan.dll"; To = 'srDD_Vulkan.dll' },
  @{ From = "$RendererBuild\srDD_D3D9.dll";   To = 'srDD_D3D9.dll' },
  @{ From = "$VpBuild\srVP_Modern.dll";       To = 'srVP_Modern.dll' }
)
$settings = @(
  @{ From = "$PSScriptRoot\..\supreme-asi\Supreme.ini";  To = 'Supreme.ini' }
)
foreach ($c in $copies) { if (-not (Test-Path $c.From)) { throw "Missing $($c.From) - build first" } }

# dxwrapper is no longer used: move an earlier install's files out of the way (dxwrapper.dll shows that
# ddraw.dll is dxwrapper's and not something else).
if (Test-Path "$GameDir\dxwrapper.dll") {
  $old = Join-Path $GameDir '_dxwrapper_old'
  New-Item -ItemType Directory -Force $old | Out-Null
  foreach ($name in 'ddraw.dll', 'dinput.dll', 'dxwrapper.dll', 'dxwrapper.ini') {
    if (Test-Path "$GameDir\$name") { Move-Item "$GameDir\$name" (Join-Path $old $name) -Force; "moved     $name to _dxwrapper_old" }
  }
}

foreach ($c in $copies) {
  Copy-Item $c.From (Join-Path $GameDir $c.To) -Force
  "copied    $($c.To)"
}
foreach ($s in $settings) {
  $dest = Join-Path $GameDir $s.To
  if ((Test-Path $dest) -and -not $Force) { "kept      $($s.To) (use -Force to overwrite)"; continue }
  Copy-Item $s.From $dest -Force
  "copied    $($s.To)"
}
if (Select-String -Path "$GameDir\Supreme.ini" -Pattern '^\s*Renderer\s*=\s*DirectX7\s*$' -Quiet) {
  Write-Warning 'Supreme.ini has Renderer = DirectX7 (the old default). Set it to Vulkan to use our renderer.'
}
