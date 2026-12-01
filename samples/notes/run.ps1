# Runs the Notes sample from its project root (it reads packages/, locales/ and the theme from there).
#   .\samples\notes\run.ps1                       a visible window, frame target off, a 3000-note demo library
#   .\samples\notes\run.ps1 -FrameTarget hybrid   try runtime.frameTarget (off | hybrid | always)
#   .\samples\notes\run.ps1 -Seed 0               your own notes, saved under -DataDir
#   .\samples\notes\run.ps1 -CheckShot out.png    (live window: check row 0, settle, write what it painted)
#   .\samples\notes\run.ps1 -Bench                hidden-window A/B of the three modes (cursor, sort, typing)
# Build first: cmake -S samples/notes -B build/notes-rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DTESSERA_SOURCE_DIR=.
#              ninja -C build/notes-rel notes   (from a vcvars64 shell)
param(
    [ValidateSet('off', 'hybrid', 'always')][string]$FrameTarget = 'off',
    [int]$Seed = 3000,
    [string]$Exe = (Join-Path $PSScriptRoot '..\..\build\notes-rel\notes.exe'),
    [string]$Font = (Join-Path $PSScriptRoot '..\..\tests\fixtures\fonts\NotoSans-Regular.ttf'),
    [string]$DataDir = (Join-Path $PSScriptRoot '..\..\build\notes-rel\data'),
    [switch]$Bench,
    [string]$CheckShot = ''
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path $Exe)) { throw "notes.exe not found at $Exe; build it first (see the header of this script)" }
Push-Location $PSScriptRoot
try {
    $common = @('--font', (Resolve-Path $Font).Path, '--data-dir', $DataDir)
    if ($CheckShot) {
        & $Exe @common --seed $Seed --script check-shot --frame-target always --shot $CheckShot
    } elseif ($Bench) {
        foreach ($mode in 'off', 'hybrid', 'always') {
            & $Exe @common --seed $Seed --script all --frame-target $mode
        }
    } else {
        $args2 = $common + @('--frame-target', $FrameTarget)
        if ($Seed -gt 0) { $args2 += @('--seed', $Seed) }
        & $Exe @args2
    }
} finally { Pop-Location }
