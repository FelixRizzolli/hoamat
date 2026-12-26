# Goes to the places of Content/Hoamat/Fields/stage.json in the real map, takes pictures and measures. Pictures: build\fields\look
#   tools\look-fields.ps1 [-Scenes vine_lane,apple_lane,slope_montan] [-NaniteFoliage] [-Into look2] [-Detail 1]     full crowns, if the project has it off; another folder; 1 or 0: plants drawn less far
param([string]$Engine = '', [int]$Seconds = 540, [string]$Scenes = '', [switch]$NaniteFoliage, [string]$Into = 'look', [int]$Detail = 2)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue 'render' $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\fields"
New-Item -ItemType Directory -Force $out | Out-Null
$look = "$out\$Into"
New-Item -ItemType Directory -Force $look | Out-Null
$log = "$out\$Into.log"
$more = @()
if ($Scenes) { $more += "-HoamatFieldsScenes=`"$Scenes`"" }
if ($Detail -ne 2) { $more += "-dpcvars=Hoamat.Fields.Detail=$Detail" }
if ($NaniteFoliage) { $more += '-ini:Engine:[/Script/Engine.RendererSettings]:r.Nanite.Foliage=True' }
$run = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList (@("`"$root\game\Hoamat.uproject`"", '/Game/Hoamat/Maps/L_AuerMontan?game=/Script/Engine.GameModeBase', '-game',
    "-HoamatFieldsStage=`"$($look -replace '\\', '/')`"", '-RenderOffscreen', '-ResX=1600', '-ResY=900', '-unattended', '-nosplash', '-nosound', '-multiprocess', "-abslog=`"$log`"") + $more)
$run.PriorityClass = 'BelowNormal'
if (-not $run.WaitForExit($Seconds * 1000)) { $run.Kill(); Write-Host 'Stopped, it took too long' }
$lines = Select-String -Path $log -Pattern 'HOAMAT |LogHoamatFields: (Warning|Error)|Fatal error|Assertion|Ensure' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
$lines
if (-not ($lines -match 'HOAMAT stage finished')) { throw "The scenes did not finish, see $log" }
