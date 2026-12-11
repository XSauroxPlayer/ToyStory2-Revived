# Builds the release: our ddraw.dll, the launcher (which copies the game from the player's original disc on first
# start), settings and readme. The game itself is not in it.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
# Writes dist\Toy Story 2\ and dist\ToyStory2-Revived.zip. Needs 7-Zip and Visual Studio 2022 (C++).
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
New-Item -ItemType Directory -Force $game | Out-Null
$files = "wrapper\build\ddraw\Release\ddraw.dll", "wrapper\build\launcher\Release\ToyStory2.exe",
         "wrapper\ToyStory2Revived.ini", "docs\README-Revived.txt"
foreach ($f in $files) {
    $src = Join-Path $root $f
    if (-not (Test-Path $src)) { throw "missing from the release: $f" }
    Copy-Item $src $game
}

& $sevenZip a -tzip -mx=9 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1KB)) KB)"
