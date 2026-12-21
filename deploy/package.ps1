param(
  [string]$DxWrapperBin = "$PSScriptRoot\..\dxwrapper\bin\Release",
  [string]$AsiBuild = "$PSScriptRoot\..\supreme-asi\build\Release",
  [string]$VulkanBuild = "$PSScriptRoot\..\srdd\build\Release",
  [string]$VpBuild = "$PSScriptRoot\..\srvp\build\Release",
  [string]$OutDir = "$PSScriptRoot\..\build\package",
  [string]$Version = 'dev'
)
# Builds the player package: everything that goes next to Supreme.exe, plus a readme and
# licences. Never contains any of the game's own files. Prints the path of the zip.
$ErrorActionPreference = 'Stop'

$name = "absolute-supreme-$Version"
$stage = Join-Path $OutDir $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage, "$stage\licenses", "$stage\optional" | Out-Null

$files = @(
  @{ From = "$DxWrapperBin\stub.dll";                    To = 'dinput.dll' },
  @{ From = "$DxWrapperBin\stub.dll";                    To = 'ddraw.dll' },
  @{ From = "$DxWrapperBin\dxwrapper.dll";               To = 'dxwrapper.dll' },
  @{ From = "$AsiBuild\Supreme.asi";                     To = 'Supreme.asi' },
  @{ From = "$PSScriptRoot\dxwrapper.ini";               To = 'dxwrapper.ini' },
  @{ From = "$PSScriptRoot\..\supreme-asi\Supreme.ini";  To = 'Supreme.ini' },
  @{ From = "$PSScriptRoot\package-readme.txt";          To = 'Absolute-Supreme-README.txt' },
  @{ From = "$DxWrapperBin\License.txt";                 To = 'licenses\dxwrapper-License.txt' },
  # Opt-in: inactive in optional\ (the game only looks for srDD_*.dll next to Supreme.exe).
  @{ From = "$VulkanBuild\srDD_Vulkan.dll";              To = 'optional\srDD_Vulkan.dll' },
  # Opt-in too: sr.dll uses every srVP_*.dll next to Supreme.exe, so in optional\ it is inactive.
  @{ From = "$VpBuild\srVP_Modern.dll";                  To = 'optional\srVP_Modern.dll' },
  @{ From = "$VulkanBuild\..\_deps\vulkanheaders-src\LICENSES\MIT.txt"; To = 'licenses\Vulkan-Headers-MIT.txt' }
)
foreach ($f in $files) {
  if (-not (Test-Path $f.From)) { throw "Missing $($f.From) - build first" }
  Copy-Item $f.From (Join-Path $stage $f.To)
}
(Get-Content "$stage\Absolute-Supreme-README.txt" -Raw).Replace('{{VERSION}}', $Version) |
  Set-Content "$stage\Absolute-Supreme-README.txt" -NoNewline

$binaries = @((Get-ChildItem $stage -Filter *.dll -Recurse).FullName) + "$stage\Supreme.asi"
& "$PSScriptRoot\check-imports.ps1" -Files $binaries

$zip = Join-Path $OutDir "$name.zip"
Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
$zip
