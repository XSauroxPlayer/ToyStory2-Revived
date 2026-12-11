# Builds the playable release: the game files from the two original disc images plus our ddraw.dll, launcher,
# settings and readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 [-En path\to\EN.iso|zip] [-It path\to\IT.iso|zip]
# Writes dist\Toy Story 2\ and dist\ToyStory2-Revived.zip. Needs Python 3, 7-Zip and Visual Studio 2022 (C++).
param([string]$En = "", [string]$It = "")
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "Toy Story 2"
$zip = Join-Path $dist "ToyStory2-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
$discArgs = @()
if ($En) { $discArgs += "--en", $En }
if ($It) { $discArgs += "--it", $It }
python (Join-Path $root "tools\build.py") @discArgs --out $game
if ($LASTEXITCODE) { throw "tools\build.py failed" }

Copy-Item (Join-Path $root "wrapper\build\ddraw\Release\ddraw.dll") $game
Copy-Item (Join-Path $root "wrapper\build\launcher\Release\ToyStory2.exe") $game
Copy-Item (Join-Path $root "wrapper\ToyStory2Revived.ini") $game
Copy-Item (Join-Path $root "docs\README-Revived.txt") $game

# a release is complete or it is not made
$required = "toy2_en.exe", "toy2_it.exe", "ddraw.dll", "ToyStory2.exe", "ToyStory2Revived.ini", "README-Revived.txt",
            "data\common\toy2.cfg", "data\common\cd\validate.tta", "data\en\cd\rtlibs", "data\it\cd\rtlibs"
foreach ($f in $required) {
    if (-not (Test-Path (Join-Path $game $f))) { throw "missing from the release: $f" }
}

& $sevenZip a -tzip -mx=7 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"
