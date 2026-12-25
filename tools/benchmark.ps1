# Measures how many jobs this PC should run at once, and sets the limit of the queue to that.
#   tools\benchmark.ps1 test              tests without graphics
#   tools\benchmark.ps1 render -Most 4    pictures of the game
#   tools\benchmark.ps1 test -Dry         only shows what it would run
# -Root is the checkout to use; it needs a built HoamatEditor target. Close all Unreal and Blender windows first.
param([ValidateSet('test', 'render')][string]$Kind = 'test', [int]$Most = 8, [string]$Root = '', [string]$Engine = '', [switch]$Force, [switch]$Dry)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
if (-not $Root) { $Root = Split-Path $PSScriptRoot }
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$more = @()
if ($Force) { $more += '--force' }
if ($Dry) { $more += '--dry' }
& (Get-QueuePython) "$PSScriptRoot\jobs\benchmark.py" $Kind (Resolve-Path $Root).Path.TrimEnd('\') $Engine.TrimEnd('\') --most $Most @more
exit $LASTEXITCODE
