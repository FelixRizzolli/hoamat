# Sends jobs through the queue of this PC. Used by the scripts in tools\, see docs\job-queue.md.

function Get-QueuePython {
    $tools = Split-Path $PSScriptRoot
    $main = Split-Path (git -C $tools rev-parse --path-format=absolute --git-common-dir)
    $found = @("$main\.venv\Scripts\python.exe", (Get-Command python -ErrorAction SilentlyContinue).Source) |
        Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if (-not $found) { throw 'The job queue needs Python 3.' }
    $found
}

# The job goes through a file, because Windows PowerShell loses quotes in arguments.
function Invoke-Queue([string]$Kind, [string]$Name, [string]$Script, [string]$Place, [string[]]$Command) {
    $file = Join-Path ([IO.Path]::GetTempPath()) "hoamat-job-$([guid]::NewGuid()).json"
    $job = @{ kind = $Kind; name = $Name; script = $Script; place = $Place; command = @($Command); folder = (Get-Location).ProviderPath }
    [IO.File]::WriteAllText($file, (ConvertTo-Json $job -Depth 4))
    & (Get-QueuePython) "$PSScriptRoot\queue_jobs.py" run $file
}

# For the top of a script: runs the same script with the same parameters as a job, and ends with its exit code.
# Goes straight on when the script already runs as a job.
function Join-Queue([string]$Kind, [string]$Path, $Bound) {
    if ($env:HOAMAT_JOB) { return }
    $command = @($Path)
    $rest = @()
    $name = @([IO.Path]::GetFileNameWithoutExtension($Path))
    foreach ($key in $Bound.Keys | Sort-Object) {
        $value = $Bound[$key]
        if ($value -is [array]) { $rest += $value }
        elseif ($value -is [switch]) { if ($value) { $command += "-$key" } else { continue } }
        elseif ("$value" -eq '') { continue }
        else { $command += "-${key}:$value" }
        # what changes the need of memory belongs to the name under which it is measured
        if ($key -in 'Map', 'Area', 'Person', 'Runs') { $name += "$key=$(("$value" -split '[/\\:]')[-1])" }
        elseif ($key -notin 'Engine', 'Python', 'Minutes', 'MaxMinutes', 'TimeoutMinutes', 'Seconds', 'Name') { $name += $key }
    }
    Invoke-Queue $Kind ($name -join ' ') $name[0] (Split-Path (Split-Path $PSScriptRoot)) ($command + $rest)
    exit $LASTEXITCODE
}
