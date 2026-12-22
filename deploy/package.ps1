param(
  [string]$DxWrapperBin = "$PSScriptRoot\..\dxwrapper\bin\Release",
  [string]$AsiBuild = "$PSScriptRoot\..\supreme-asi\build\Release",
  [string]$VulkanBuild = "$PSScriptRoot\..\srdd\build\Release",
  [string]$VpBuild = "$PSScriptRoot\..\srvp\build\Release",
  [string]$OutDir = "$PSScriptRoot\..\build\package",
  [string]$Version = 'dev',
  # Also build the Inno Setup installer (needs Inno Setup 6: ISCC.exe on PATH or in its usual folder).
  [switch]$Installer
)
# Builds the player package: everything that goes next to Supreme.exe, plus a readme and
# licences. Never contains any of the game's own files. Prints the path of the zip (and, with
# -Installer, of absolute-supreme-<version>-setup.exe built from the same files).
$ErrorActionPreference = 'Stop'

$name = "absolute-supreme-$Version"
$stage = Join-Path $OutDir $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage, "$stage\licenses" | Out-Null

$files = @(
  @{ From = "$DxWrapperBin\stub.dll";                    To = 'dinput.dll' },
  @{ From = "$DxWrapperBin\stub.dll";                    To = 'ddraw.dll' },
  @{ From = "$DxWrapperBin\dxwrapper.dll";               To = 'dxwrapper.dll' },
  @{ From = "$AsiBuild\Supreme.asi";                     To = 'Supreme.asi' },
  @{ From = "$PSScriptRoot\dxwrapper.ini";               To = 'dxwrapper.ini' },
  @{ From = "$PSScriptRoot\..\supreme-asi\Supreme.ini";  To = 'Supreme.ini' },
  @{ From = "$PSScriptRoot\package-readme.txt";          To = 'Absolute-Supreme-README.txt' },
  @{ From = "$PSScriptRoot\..\LICENSE";                  To = 'licenses\Absolute-Supreme-LICENSE.txt' },
  @{ From = "$DxWrapperBin\License.txt";                 To = 'licenses\dxwrapper-License.txt' },
  # Inert until chosen: sr.dll loads only the renderer [Display] Renderer names (DirectX7 by default).
  @{ From = "$VulkanBuild\srDD_Vulkan.dll";              To = 'srDD_Vulkan.dll' },
  @{ From = "$VulkanBuild\srDD_D3D9.dll";                To = 'srDD_D3D9.dll' },
  # Active by default: sr.dll uses every srVP_*.dll next to Supreme.exe (delete it to go back).
  @{ From = "$VpBuild\srVP_Modern.dll";                  To = 'srVP_Modern.dll' },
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

# Every binary of ours must come from the same build (cmake/Version.cmake), or bug reports mislead.
$ours = @($binaries | ForEach-Object { (Get-Item $_).VersionInfo } | Where-Object ProductName -eq 'Absolute Supreme')
$versions = @($ours.FileVersion | Sort-Object -Unique)
if ($Version -match '^(v\d|ci-)' -and ($versions.Count -ne 1 -or $versions[0] -ne $Version)) {
  throw "The binaries say $($versions -join ', ') but the package is $Version"
}
"Versions: $($versions -join ', ')"

$zip = Join-Path $OutDir "$name.zip"
Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
$zip

if ($Installer) {
  $iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
  if (-not $iscc) {
    $iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
              "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
  }
  if (-not $iscc) { throw 'Inno Setup 6 (ISCC.exe) not found: install it, or leave out -Installer' }
  & $iscc /Q "/DStageDir=$((Resolve-Path $stage).Path)" "/DAppVersion=$Version" "/O$((Resolve-Path $OutDir).Path)" `
    "$PSScriptRoot\installer\absolute-supreme.iss"
  if ($LASTEXITCODE) { throw "ISCC failed ($LASTEXITCODE)" }
  Join-Path $OutDir "$name-setup.exe"
}
