# Runs any heavy command through the queue of this PC. Kinds: test, render, build, import, blender, cook, bake.
#   tools\run-job.ps1 blender blender.exe --background --python pipeline\vehicles\golf\build.py
#   tools\run-job.ps1 render "C:\...\UnrealEditor.exe" C:\...\Hoamat.uproject -game
# The other scripts in tools\ go through the queue by themselves. See docs\job-queue.md.
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
if ($args.Count -lt 2) { throw 'tools\run-job.ps1 <kind> <command> [arguments]' }
$command = @($args[1..($args.Count - 1)] | ForEach-Object { "$_" })
$place = git rev-parse --show-toplevel 2>$null
if (-not $place) { $place = (Get-Location).ProviderPath }
# measured under the name of the program and of the first script it gets
$program = [IO.Path]::GetFileNameWithoutExtension($command[0])
$script = $command | Select-Object -Skip 1 | Where-Object { $_ -match '\.(py|ps1|sh|uproject)$' } | Select-Object -First 1
$name = if ($script) { "$program $(($script -split '[/\\]')[-1])" } else { $program }
if ($script -like '*.py') { $name = "$program $((($script -split '[/\\]') | Select-Object -Last 2) -join '/')" }
Invoke-Queue $args[0] $name $name $place $command
exit $LASTEXITCODE
