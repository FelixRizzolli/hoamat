# Small pictures of the skin, make-up and tattoo choices for the interface. Needs the built character
# (tools\build-character.ps1) and runs the game once.
[CmdletBinding()]
param([string]$Engine = '', [string]$Python = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Python) {
    # a worktree uses the Python of the main checkout
    $main = Split-Path (git -C $root rev-parse --path-format=absolute --git-common-dir)
    $Python = @("$root\.venv\Scripts\python.exe", "$main\.venv\Scripts\python.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $Python) { throw 'No Python found, pass one with numpy and pillow with -Python.' }
}
$pictures = "$root\build\character\thumbs"
$list = "$root\build\character\thumbs.json"
New-Item -ItemType Directory -Force $pictures | Out-Null
& $Python "$root\tools\make_skin_thumbs.py" list $list $pictures
if ($LASTEXITCODE) { throw 'Cannot write the picture list.' }
& "$PSScriptRoot\test-character.ps1" -Engine $Engine -Python $Python $list
if ($LASTEXITCODE) { throw 'Cannot take the pictures.' }
& $Python "$root\tools\make_skin_thumbs.py" make $pictures "$root\build\character\skin_art"
if ($LASTEXITCODE) { throw 'Cannot make the thumbnails.' }
