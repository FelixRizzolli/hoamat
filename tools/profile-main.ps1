# Where the time of a frame goes: 15 s standing and 15 s driving at the church square of Montan, in the game as a player starts it.
#   tools\profile-main.ps1 [-Name before]
# Writes the frame times to build\profile\<Name>\report.txt, and from the trace the cost of every timer of the game thread to
# standing.csv and driving.csv. "-game" is the editor's build: it costs more than a packaged Development game.
param([string]$Name = 'now', [int]$Minutes = 5, [string]$Engine = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\profile\$Name"
New-Item -ItemType Directory -Force $out | Out-Null
Remove-Item "$out\report.txt", "$out\*.csv", "$out\game.utrace" -ErrorAction SilentlyContinue
$slashes = $out -replace '\\', '/'
"commit $(git -C $root log -1 --format='%h %s')"
$game = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList @("`"$root\game\Hoamat.uproject`"", '-game', '-unattended', '-nosplash', '-DeterministicAudio',
    '-RenderOffscreen', '-windowed', '-ResX=1280', '-ResY=720', '-NoVSync', "-HoamatMainTest=`"$slashes/report.txt`"", '-HoamatProfile', '-trace=cpu,frame,bookmark,region', '-statnamedevents',
    "-tracefile=`"$slashes/game.utrace`"", "-abslog=`"$out\test.log`"")
$null = $game.Handle
if (-not $game.WaitForExit($Minutes * 60000)) { $game.Kill(); throw "Stopped after $Minutes minutes" }
Get-Content "$out\report.txt" -Encoding UTF8
"warnings of our modules in this run: $(@(Select-String "$out\test.log" -Pattern 'LogHoamat\w*: Warning').Count)"
$insights = Start-Process "$Engine\Engine\Binaries\Win64\UnrealInsights.exe" -PassThru -ArgumentList "-OpenTraceFile=`"$out\game.utrace`"", '-AutoQuit', '-NoUI', "-abslog=`"$out\insights.log`"",
    "-ExecOnAnalysisCompleteCmd=`"TimingInsights.ExportTimerStatistics $slashes/{region}.csv -region=Standing,Driving -threads=GameThread`""
$null = $insights.Handle
if (-not $insights.WaitForExit(180000)) { $insights.Kill(); throw 'The analysis of the trace was not finished in 3 minutes' }
foreach ($file in Get-ChildItem "$out\*.csv") { "$($file.Name) $($file.Length) bytes" }
