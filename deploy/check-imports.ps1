param([Parameter(Mandatory)] [string[]]$Files)
# Fails if any of the given DLLs imports a runtime that players would have to install
# (Visual C++ redistributable, Universal CRT forwarders, D3DX). Everything we ship must
# depend on Windows system DLLs only: Supreme.asi and dxwrapper link the CRT statically (/MT).
$ErrorActionPreference = 'Stop'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -prerelease -products * -property installationPath | Select-Object -First 1
$dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC" -Recurse -Filter dumpbin.exe |
  Where-Object FullName -Match 'Hostx64\\x86\\dumpbin\.exe$' | Select-Object -First 1
if (-not $dumpbin) { throw 'dumpbin.exe not found (needs the MSVC x86 build tools)' }

$deny = '^(vcruntime|msvcp|msvcr|ucrtbase|concrt|vcomp|vccorlib|api-ms-win-crt-|d3dx|d3dcompiler_)'
$failed = @()
foreach ($file in $Files) {
  $deps = & $dumpbin.FullName /nologo /dependents $file |
    ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^[\w.-]+\.dll$' }
  "{0}: {1}" -f (Split-Path $file -Leaf), (($deps | Sort-Object -Unique) -join ', ')
  $bad = $deps | Where-Object { $_ -match $deny }
  if ($bad) { $failed += "$(Split-Path $file -Leaf) needs $($bad -join ', ')" }
}
if ($failed) { throw "Redistributable runtime dependency found:`n  $($failed -join "`n  ")" }
'Imports OK: Windows system DLLs only.'
