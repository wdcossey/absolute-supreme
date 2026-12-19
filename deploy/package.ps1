param(
  [string]$DxWrapperBin = "$PSScriptRoot\..\dxwrapper\bin\Release",
  [string]$AsiBuild = "$PSScriptRoot\..\supreme-asi\build\Release",
  [string]$OutDir = "$PSScriptRoot\..\build\package",
  [string]$Version = 'dev'
)
# Builds the player package: everything that goes next to Supreme.exe, plus a readme and
# licences. Never contains any of the game's own files. Prints the path of the zip.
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
  @{ From = "$DxWrapperBin\License.txt";                 To = 'licenses\dxwrapper-License.txt' }
)
foreach ($f in $files) {
  if (-not (Test-Path $f.From)) { throw "Missing $($f.From) - build first" }
  Copy-Item $f.From (Join-Path $stage $f.To)
}
(Get-Content "$stage\Absolute-Supreme-README.txt" -Raw).Replace('{{VERSION}}', $Version) |
  Set-Content "$stage\Absolute-Supreme-README.txt" -NoNewline

$binaries = @((Get-ChildItem $stage -Filter *.dll).FullName) + "$stage\Supreme.asi"
& "$PSScriptRoot\check-imports.ps1" -Files $binaries

$zip = Join-Path $OutDir "$name.zip"
Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
$zip
