# Install Blackout for OBS on Windows (run in an administrator PowerShell from the unzipped release
# folder, or after a build). Copies blackout\ into C:\ProgramData\obs-studio\plugins\. Restart OBS afterwards.
param([string]$From = "")
$ErrorActionPreference = "Stop"
if (-not $From) {
  $here = Split-Path -Parent $MyInvocation.MyCommand.Path
  foreach ($c in @("$here\blackout", "$here\..\build\stage\blackout")) {
    if (Test-Path "$c\blackout.dll") { $From = $c; break }
  }
}
if (-not $From -or -not (Test-Path "$From\blackout.dll")) { throw "could not find blackout\blackout.dll" }
$dest = "$env:ProgramData\obs-studio\plugins\blackout"
if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dest) | Out-Null
Copy-Item -Recurse $From $dest
Write-Host "installed -> $dest  (restart OBS, then right-click a source > Filters > + > Blackout)"
