# Measures how the vehicles drive in a test world made in memory, without a window, and logs the results.
#   tools\test-physics.ps1 [-Only Golf,Ape] [-Parts look,speed,brake,turn,hill,rough,crash,hitch,save,cost] [-Fps 60] [-Blind] [-Views file]
# Uses the numbers of vehicles.json as they are now. Needs a built HoamatEditor target and imported vehicles.
# Part water drives through a ford and into a pool.
# Parts glass and night compare the glass and show the lamps. -Views adds cameras: vehicle, name, at, to, fov in vehicle axes.
# The pictures are in build\physics-test. -Blind draws nothing, takes none and logs to build\physics-blind.
param([string]$Engine = '', [string]$Only = '', [string]$Parts = '', [int]$Fps = 60, [switch]$Blind, [string]$Views = '', [int]$Minutes = 60)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Blind) { 'test' } else { 'render' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\$(if ($Blind) { 'physics-blind' } else { 'physics-test' })"
New-Item -ItemType Directory -Force $out | Out-Null
$env:HOAMAT_OUT = $out -replace '\\', '/'
$env:HOAMAT_ONLY = $Only -replace ' ', ''
$env:HOAMAT_PARTS = $Parts -replace ' ', ''
$env:HOAMAT_VIEWS = if ($Views) { "$(Resolve-Path $Views)" } else { "" }
$env:HOAMAT_FPS = "$Fps"
$env:HOAMAT_BLIND = if ($Blind) { '1' } else { '' }
$log = "$out\test.log"
$editor = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @(
    "`"$root\game\Hoamat.uproject`"", '/Engine/Maps/Entry', '-ExecCmds="py test_physics.py"', $(if ($Blind) { '-nullrhi' } else { '-RenderOffscreen' }),
    '-unattended', '-nosplash', '-nosound', '-UseFixedTimeStep', "-FPS=$Fps", "-abslog=`"$log`"")
# not -Wait, which also waits for helper programs the editor leaves running
if (-not $editor.WaitForExit($Minutes * 60000)) { Stop-Process -Id $editor.Id -Force; Write-Host "Stopped after $Minutes minutes" }
Select-String -Path $log -Pattern 'HOAMAT |LogPython: Error' | ForEach-Object Line
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Test failed, see $log" }
if (Select-String -Path $log -Pattern 'HOAMAT FAIL' -Quiet) { Write-Host "Checks failed, see $log"; exit 1 }
