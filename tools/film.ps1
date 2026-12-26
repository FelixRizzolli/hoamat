# Films moving shots in the game, one picture per frame. The plan is described in docs\film.md
#   tools\film.ps1 -Plan C:\somewhere\plan.json [-Fps 30] [-Width 1920] [-Height 1080] [-Title] [-RealTime]
#   -Title      begins at the title screen instead of the map, for menus
#   -RealTime   no fixed step: screens that move with the clock of the wall. times.txt of a shot tells when each picture was made
# Pictures: <out of the plan>\<shot>\00000.png. They do not belong into Git.
param([Parameter(Mandatory = $true)][string]$Plan, [int]$Fps = 30, [int]$Width = 1920, [int]$Height = 1080, [switch]$Title, [switch]$RealTime, [int]$Minutes = 40, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$Plan = (Resolve-Path $Plan).Path
$out = (Get-Content $Plan -Raw -Encoding UTF8 | ConvertFrom-Json).out
New-Item -ItemType Directory -Force $out | Out-Null
$log = "$out\film.log"
$arguments = @("`"$root\game\Hoamat.uproject`"")
if (-not $Title) { $arguments += '/Game/Hoamat/Maps/L_AuerMontan' }
$arguments += '-game', '-unattended', '-nosplash', '-nosound', '-RenderOffscreen', '-windowed', '-ForceRes', "-ResX=$Width", "-ResY=$Height",
    "-HoamatFilm=`"$($Plan -replace '\\', '/')`"", "-abslog=`"$log`"",
    '-dpcvars=r.ScreenPercentage=100,r.MotionBlurQuality=4,r.Streaming.PoolSize=6000,r.DepthOfFieldQuality=4,sg.ShadowQuality=3,sg.GlobalIlluminationQuality=3,sg.ReflectionQuality=3,sg.EffectsQuality=3,sg.PostProcessQuality=3,sg.TextureQuality=3,sg.ViewDistanceQuality=3'
$arguments += if ($RealTime) { "-ExecCmds=`"t.MaxFPS $Fps`"" } else { '-UseFixedTimeStep', "-FPS=$Fps" }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList $arguments
$null = $run.Handle
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit($Minutes * 60000)) { $run.Kill(); throw "Stopped after $Minutes minutes, see $log" }
Select-String -Path $log -Pattern 'FILM |Fatal error|Assertion failed|out of video memory' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
if ($run.ExitCode -ne 0 -or -not (Select-String -Path $log -Pattern 'FILM done' -Quiet)) { throw "The film is not complete, see $log" }
