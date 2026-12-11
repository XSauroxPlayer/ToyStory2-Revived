# Runs toy2_<lang>.exe from game\ (or -Game) on a hidden desktop of its own (tools/deskrun.c): nothing appears on the user's
# screen, nothing is heard (TS2_MUTE) and the real mouse and keyboard are untouched (the game sees only the scripted
# keys of -Keys, injected by our ddraw.dll into DirectInput).
# Our ddraw.dll saves the frames it shows to game\shots every -ShotsEvery seconds (TS2_SHOTS); the log is
# game\ddraw_log.txt, printed at the end.
# Usage: powershell -File tools/run_test.ps1 [-Lang it|en] [-Seconds 40] [-ShotsEvery 2] [-LogLevel 2]
#        [-Keys "8:Enter 12:Down 13:Enter"] [-Ini "display.render_scale=1"] [-Extra @{TS2_DUMP_FRAME="300"}]
#        [-WinShots 5]   (PrintWindow captures of the game's windows every 5 s, in scratch\test)
#        [-KeepSave]     (keep what the test writes to save\<lang>; by default each test starts from the disc's
#                         settings and the player's saves come back afterwards)
#        [-Sound]        (do not mute)
#        [-Game "dist\Toy Story 2"]  (another game folder, e.g. the release)
#        [-Launcher]     (start through ToyStory2.exe --lang <Lang>)
param([int]$Seconds = 40, [double]$ShotsEvery = 2, [int]$LogLevel = 2, [string]$Keys = "", [string]$Ini = "",
      [hashtable]$Extra = @{}, [int]$WinShots = 0, [switch]$KeepSave, [switch]$Sound,
      [ValidateSet("it", "en")][string]$Lang = "it", [string]$Game = "", [switch]$Launcher)

$root = Split-Path -Parent $PSScriptRoot
$game = if ($Game) { (Resolve-Path $Game).Path } else { Join-Path $root "game" }
$deskrun = Join-Path $root "wrapper\build\tools\Release\deskrun.exe"
$out = Join-Path $root "scratch\test"
New-Item -ItemType Directory -Force $out | Out-Null
if (Get-Process "toy2_*" -ErrorAction SilentlyContinue) { Write-Error "the game is already running"; exit 1 }

# the player's saves and settings (save\<lang>) are put aside and come back after the test
$save = Join-Path $game "save\$Lang"
$saveBackup = Join-Path $out "save.player.$Lang"
Remove-Item $saveBackup -Recurse -Force -ErrorAction SilentlyContinue
if (Test-Path $save) { Copy-Item $save $saveBackup -Recurse -Force }
if (-not $KeepSave) { Remove-Item $save -Recurse -Force -ErrorAction SilentlyContinue }

Remove-Item (Join-Path $game "shots\*") -ErrorAction SilentlyContinue
Remove-Item (Join-Path $game "ddraw_log.txt") -ErrorAction SilentlyContinue
$env:TS2_LOG_LEVEL = $LogLevel
$env:TS2_SHOTS = $ShotsEvery.ToString([cultureinfo]::InvariantCulture)
$env:TS2_BACKGROUND_INPUT = 1
$env:TS2_MUTE = if ($Sound) { "0" } else { "1" }
# a test with no keys must not read the real keyboard either: a key nobody presses
$env:TS2_TEST_KEYS = if ($Keys) { $Keys } else { "9999:F12" }
foreach ($k in $Extra.Keys) { Set-Item "env:$k" $Extra[$k] }

$iniPath = Join-Path $game "ToyStory2Revived.ini"
$iniBackup = Get-Content $iniPath -Raw
# the game on the hidden desktop must never hold the user's cursor (ClipCursor is session-wide)
$Ini = "mouse.capture=off;display.topmost=0;$Ini"
foreach ($set in ($Ini -split ';' | Where-Object { $_ })) {
    # "section.key=value"
    $sk, $value = $set -split '=', 2
    $section, $key = $sk -split '\.', 2
    $lines = Get-Content $iniPath
    $in = $false; $done = $false
    $lines = foreach ($l in $lines) {
        if ($l -match '^\[(.+)\]') { $in = $matches[1] -eq $section }
        if ($in -and -not $done -and $l -match "^$key\s*=") { "$key=$value"; $done = $true } else { $l }
    }
    Set-Content $iniPath $lines
}

Remove-Item (Join-Path $out "win_*.bmp") -ErrorAction SilentlyContinue
if ($Launcher) { & $deskrun $Seconds $WinShots $out (Join-Path $game "ToyStory2.exe") --lang $Lang }
else { & $deskrun $Seconds $WinShots $out (Join-Path $game "toy2_$Lang.exe") }
"exit code $LASTEXITCODE"
Set-Content $iniPath $iniBackup -NoNewline
if (-not $KeepSave) {
    Remove-Item $save -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $saveBackup) { Copy-Item $saveBackup $save -Recurse -Force }
}
foreach ($k in $Extra.Keys) { Remove-Item "env:$k" }
"--- ddraw_log.txt"
Get-Content (Join-Path $game "ddraw_log.txt") -Tail 80
"--- shots"
Get-ChildItem (Join-Path $game "shots") -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Name
