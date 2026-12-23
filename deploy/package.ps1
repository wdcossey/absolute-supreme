param(
  [string]$LoaderBuild = "$PSScriptRoot\..\loader\build\Release",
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
# -Installer, of absolute-supreme-<version>-setup.exe built from the same files, with its own readme).
$ErrorActionPreference = 'Stop'

$name = "absolute-supreme-$Version"
$stage = Join-Path $OutDir $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage, "$stage\licenses" | Out-Null

$files = @(
  @{ From = "$LoaderBuild\dinput.dll";                   To = 'dinput.dll' },
  @{ From = "$AsiBuild\Supreme.asi";                     To = 'Supreme.asi' },
  @{ From = "$PSScriptRoot\..\supreme-asi\Supreme.ini";  To = 'Supreme.ini' },
  @{ From = "$PSScriptRoot\..\LICENSE";                  To = 'licenses\Absolute-Supreme-LICENSE.txt' },
  # sr.dll loads only the renderer [Display] Renderer names (Vulkan by default; D3D9 where that fails).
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

# package-readme.txt serves the zip and the installer: lines between {{#zip}} and {{/zip}} are only for the
# zip, those between {{#setup}} and {{/setup}} only for the installer.
function Write-Readme([string]$For, [string]$Path) {
  $other = if ($For -eq 'zip') { 'setup' } else { 'zip' }
  $text = (Get-Content "$PSScriptRoot\package-readme.txt" -Raw).Replace("`r`n", "`n")
  $text = $text -replace "(?s)\{\{#$other\}\}\n.*?\{\{/$other\}\}\n", '' -replace "\{\{[#/]$For\}\}\n", ''
  $text = $text.Replace('{{VERSION}}', $Version)
  if ($text.Contains('{{')) { throw "package-readme.txt: unknown or unclosed {{...}} mark" }
  Set-Content $Path $text -NoNewline
}
Write-Readme zip "$stage\Absolute-Supreme-README.txt"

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
  $setupReadme = Join-Path (Resolve-Path $OutDir).Path "$name-setup-readme.txt"
  Write-Readme setup $setupReadme
  & $iscc /Q "/DReadme=$setupReadme" "/DStageDir=$((Resolve-Path $stage).Path)" "/DAppVersion=$Version" "/O$((Resolve-Path $OutDir).Path)" `
    "$PSScriptRoot\installer\absolute-supreme.iss"
  if ($LASTEXITCODE) { throw "ISCC failed ($LASTEXITCODE)" }
  Join-Path $OutDir "$name-setup.exe"
}
