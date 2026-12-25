# See a model made in Blender on the Dreamcast: build the disc (unless
# -SkipBuild), then boot it in Flycast, which opens Extras > Model Viewer on
# "Your creature" (costume/creature/creature.emd, which the add-on's "Show in
# the model viewer" writes) by itself. The Blender add-on runs this; by hand:
#
#   powershell -File dreamcast\tools\model\test_viewer.ps1
#
# The title is sent to the viewer through g_Re1DcViewerTest (Extras.cpp),
# set in the emulator's memory (its address read from the ELF with llvm-nm)
# while it still reads 0 - the game sets it to 2 once there. Uses the
# diagnostic Flycast in build/flycast-diag; its schedule.lua is put back to
# no steps when the window is closed. -Capture saves pictures at the given
# emulated seconds and closes Flycast (for checking without a window).
param(
    [switch]$SkipBuild,
    [int[]]$Capture
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$live = Join-Path $repo 'dreamcast\port\build\live'
$diag = Join-Path $repo 'build\flycast-diag'
$nm = Join-Path $env:USERPROFILE '.local\share\retcomm\toolchains\cmake-clang-v1\latest\bin\llvm-nm.exe'

if (-not $SkipBuild) {
    Write-Output 'Building the disc (a few minutes)...'
    $wslRepo = '/mnt/' + $repo.Substring(0, 1).ToLower() + ($repo.Substring(2) -replace '\\', '/')
    & wsl.exe -d Ubuntu -e bash -lc ". /home/user/kos/environ.sh && cd '$wslRepo' && dreamcast/port/build_live.sh cdi" | Select-String -Pattern 'Disc image|MODEL PROBLEM|Build stopped|error' | ForEach-Object { $_.Line }
    if ($LASTEXITCODE -ne 0) { throw 'The disc did not build (see the lines above).' }
}
$elf = Join-Path $live 'RESIDENT EVIL 1.elf'
$cdi = Join-Path $live 'RESIDENT EVIL 1.cdi'
if (-not (Test-Path $nm)) { throw "llvm-nm not found at $nm" }
$line = & $nm $elf | Select-String -Pattern ' _g_Re1DcViewerTest$' | Select-Object -First 1
if (-not $line) { throw 'g_Re1DcViewerTest not found in the ELF (an older disc?)' }
$address = [Convert]::ToUInt32(($line.Line -split ' ')[0], 16)

$schedule = Join-Path $diag 'schedule.lua'
@"
-- test_viewer.ps1: open the model viewer on the creature made in Blender.
return function(k)
  local poke = {}
  for f = 60, 60 * 180, 30 do poke[f] = {{0x$('{0:x}' -f $address), 1, 0}} end
  return {steps = {}, poke = poke, watch = {}}
end
"@ | Set-Content -Encoding ascii $schedule

try {
    if ($Capture) {
        & (Join-Path $diag 'run-test.ps1') -Prefix 'viewer' -At $Capture
    } else {
        Write-Output 'Starting Flycast: it opens the model viewer on your creature. Close its window when done.'
        $process = Start-Process -FilePath (Join-Path $diag 'flycast.exe') -ArgumentList ('"' + $cdi + '"') -WorkingDirectory $diag -PassThru
        $process.WaitForExit()
    }
} finally {
    @'
-- No scripted input.
return function(k)
  return {steps = {}, poke = {}, watch = {}}
end
'@ | Set-Content -Encoding ascii $schedule
}
