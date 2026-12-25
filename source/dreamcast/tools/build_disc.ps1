# Build the Dreamcast disc (RESIDENT EVIL 1.cdi) from Windows: the same
# dreamcast/port/build_live.sh cdi as in the Ubuntu window, run through WSL.
# "Build disc.bat" in the re1-dreamcast folder and the Blender add-on's
# Build disc button run this. It keeps the window open at the end so the
# result can be read.
param([switch]$NoPause)
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$wslRepo = '/mnt/' + $repo.Substring(0, 1).ToLower() + ($repo.Substring(2) -replace '\\', '/')
$started = Get-Date
Write-Output "Building the disc - this takes a few minutes..."
& wsl.exe -d Ubuntu -e bash -lc ". /home/user/kos/environ.sh && cd '$wslRepo' && dreamcast/port/build_live.sh cdi" 2>&1 |
    ForEach-Object { "$_" } |
    Where-Object { $_ -match 'Disc image|MODEL PROBLEM|Build stopped|Models checked|error:|Error ' } |
    ForEach-Object { Write-Output $_ }
$ok = $LASTEXITCODE -eq 0
$minutes = [math]::Round(((Get-Date) - $started).TotalMinutes, 1)
if ($ok) {
    Write-Output ""
    Write-Output "DONE in $minutes minutes."
    Write-Output "The disc: $repo\dreamcast\port\build\live\RESIDENT EVIL 1.cdi"
    Write-Output "Copy it to the GDEMU's SD card."
} else {
    Write-Output ""
    Write-Output "THE BUILD STOPPED - see the lines above."
}
if (-not $NoPause) { Read-Host "Press Enter to close" | Out-Null }
if (-not $ok) { exit 1 }
