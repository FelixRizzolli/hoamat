# Tests time, weather and light without a window.
#   tools\test-sky.ps1                       unit tests only
#   tools\test-sky.ps1 -Pictures look        screenshots of tools\sky-look.json, into build\sky-test
#   tools\test-sky.ps1 -Pictures cost        GPU times of each quality level, from tools\sky-cost.json
# Needs a built HoamatEditor target and the assets of tools\import-sky.ps1.
param([string]$Engine = '', [string]$Pictures = '', [string]$Only = '', [int]$Minutes = 9)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
Join-Queue $(if ($Pictures) { 'render' } else { 'test' }) $PSCommandPath $PSBoundParameters
$root = Split-Path $PSScriptRoot
if (-not $Engine) {
    $Engine = (Get-ItemProperty 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue).'5.9'
    if (-not $Engine) { $Engine = (Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9' -ErrorAction SilentlyContinue).InstalledDirectory }
    if (-not $Engine) { throw 'Unreal Engine 5.9 not found. Pass its folder with -Engine.' }
}
$out = "$root\build\sky-test"
New-Item -ItemType Directory -Force $out | Out-Null
$project = "`"$root\game\Hoamat.uproject`""

# -multiprocess: do not wait for a compile that runs in another folder
function Run([string]$Log, [string[]]$Arguments) {
    $process = Start-Process "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList ($Arguments + @('-unattended', '-nosplash', '-nosound', '-multiprocess', "-abslog=`"$Log`""))
    $process.PriorityClass = 'BelowNormal'
    if (-not $process.WaitForExit($Minutes * 60000)) { $process.Kill(); throw "Stopped after $Minutes minutes, see $Log" }
}

# also after the last test, when the game quits
function Crashed([string]$Log) {
    if (Select-String -Path $Log -Pattern 'Fatal error|Critical error|Assertion failed' -Quiet) { Write-Host "Crashed, see $Log"; exit 1 }
}

if (-not $Pictures) {
    $log = "$out\unit.log"
    Run $log @($project, '-ExecCmds="Automation RunTests Hoamat.Sky; Quit"', '-nullrhi', '-TestExit="Automation Test Queue Empty"')
    Select-String -Path $log -Pattern 'LogAutomationController.*(Result=|Error|Info:)|LogHoamatSky: Error' | ForEach-Object { $_.Line -replace '^\[.*?\]\[.*?\]', '' }
    $passed = @(Select-String -Path $log -Pattern 'Test Completed\. Result=\{Success\}').Count
    $failed = @(Select-String -Path $log -Pattern 'Test Completed\. Result=\{Fail').Count
    Write-Host "$passed passed, $failed failed"
    Crashed $log
    if ($failed -or -not $passed) { exit 1 }
    exit
}

$plan = Get-Content "$PSScriptRoot\sky-$Pictures.json" -Raw | ConvertFrom-Json
if ($Only) { $plan.shots = @($plan.shots | Where-Object { $_.name -match $Only }) }
$plan | Add-Member out ($out -replace '\\', '/') -Force
[IO.File]::WriteAllText("$out\plan.json", ($plan | ConvertTo-Json -Depth 8))
$log = "$out\$Pictures.log"
Run $log @($project, '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-RenderOffscreen', '-ForceRes', '-HoamatAlone', "-ResX=$($plan.width)", "-ResY=$($plan.height)",
    "-ExecCmds=`"Hoamat.Sky.Tour $(($out -replace '\\', '/'))/plan.json`"")
Select-String -Path $log -Pattern 'HOAMAT |LogHoamatSky: (Error|Warning)' | ForEach-Object { $_.Line -replace '^\[.*?\]\[.*?\]', '' }
if (-not (Select-String -Path $log -Pattern 'HOAMAT done' -Quiet)) { throw "Test failed, see $log" }
if (Select-String -Path $log -Pattern 'HOAMAT FAIL' -Quiet) { Write-Host "Checks failed, see $log"; exit 1 }

Crashed $log

# mean GPU times of the passes that belong to the sky
$names = 'SkyAtmosphereLUTs', 'SkyAtmosphere', 'VolumetricCloud', 'VolumetricCloudShadow', 'VolCloudReconstruction', 'VolCloudComposeOverScene', 'VolumetricFog', 'Fog'
foreach ($shot in $plan.shots) {
    $file = "$out\$($shot.name).csv"
    if (-not $shot.measure -or -not (Test-Path $file)) { continue }
    $lines = Get-Content $file
    $head = $lines[0].Split(',')
    $rows = $lines | Select-Object -Skip 1 | Where-Object { $_ -match '^[\d.,-]+$' } | ForEach-Object { , $_.Split(',') }
    $sum = 0; $text = ''
    foreach ($name in $names) {
        $column = [array]::IndexOf($head, "GPU/$name")
        if ($column -lt 0) { continue }
        $mean = ($rows | ForEach-Object { [double]$_[$column] } | Measure-Object -Average).Average
        $sum += $mean; $text += " $name $($mean.ToString('0.00'))"
    }
    Write-Host "COST $($shot.name): $($sum.ToString('0.00')) ms =$text"
}
