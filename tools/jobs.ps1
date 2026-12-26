# The queue of this PC for heavy jobs.
#   tools\jobs.ps1              what runs, who waits and for what
#   tools\jobs.ps1 stats        what each job needed so far
#   tools\jobs.ps1 cancel 12    stops job 12 or takes it out of the queue
param([ValidateSet('status', 'stats', 'cancel')][string]$What = 'status', [string]$Number = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\jobs\queue.ps1"
$rest = @($What) + @($Number | Where-Object { $_ })
& (Get-QueuePython) "$PSScriptRoot\jobs\queue_jobs.py" @rest
exit $LASTEXITCODE
