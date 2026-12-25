# Install (or update) the RE1 add-on in Blender: what "Install Blender
# add-on.bat" runs. Finds Blender, makes sure it is closed, then has it
# install the add-on from this folder (install_addon.py). -NoWait skips the
# wait for Blender to close (for testing with BLENDER_USER_CONFIG and
# BLENDER_USER_SCRIPTS pointing at scratch folders).
param([switch]$NoWait)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

$found = @()
foreach ($root in @("$env:ProgramFiles\Blender Foundation", "${env:ProgramFiles(x86)}\Blender Foundation",
                    "$env:LOCALAPPDATA\Programs\Blender Foundation")) {
    if (Test-Path $root) { $found += Get-ChildItem $root -Recurse -Filter blender.exe -Depth 2 -ErrorAction SilentlyContinue }
}
foreach ($steam in @("${env:ProgramFiles(x86)}\Steam\steamapps\common\Blender\blender.exe",
                     "$env:ProgramFiles\Steam\steamapps\common\Blender\blender.exe")) {
    if (Test-Path $steam) { $found += Get-Item $steam }
}
if (-not $found) {
    Write-Host "Blender was not found. Install it from blender.org (4.0 or newer), then run this again." -ForegroundColor Red
    exit 1
}
# the newest one
$blender = $found | Sort-Object { [version]($_.VersionInfo.FileVersion -replace '[^0-9.].*$', '') } -Descending |
    Select-Object -First 1
Write-Host "Blender: $($blender.FullName)"

while (-not $NoWait -and (Get-Process blender -ErrorAction SilentlyContinue)) {
    Write-Host "Blender is open - close it (save your work first), then press Enter." -ForegroundColor Yellow
    [void](Read-Host)
}

$ErrorActionPreference = 'Continue'      # Blender's notes on stderr are not failures
$log = & $blender.FullName -b --python-exit-code 1 --python (Join-Path $here 'install_addon.py') 2>&1 |
    ForEach-Object { "$_" }
$log | Where-Object { $_ -match 'RE1 add-on|folder:' } | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    $log | Select-Object -Last 15 | ForEach-Object { Write-Host $_ }
    Write-Host "Something went wrong (see above)." -ForegroundColor Red
    exit 1
}
Write-Host ""
Write-Host "DONE - open Blender: the RE1 tab is in the 3D view's sidebar (press N)." -ForegroundColor Green
