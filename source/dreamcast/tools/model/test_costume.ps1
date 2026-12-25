# Try a costume in Flycast: build the disc (unless -SkipBuild), then boot it
# in a window straight into the game as Chris or Jill (the port's direct boot:
# Y or X held at power-on) wearing costume folder -Slot. The Blender add-on's
# "Test in emulator" runs this; it can also be run by hand:
#
#   powershell -File dreamcast\tools\model\test_costume.ps1 -Slot CUSTOM1 -Character Jill
#
# The costume is chosen by writing g_costumeChoice in the emulator's memory
# (its address read from the ELF with llvm-nm) for the first 30 seconds, so
# the settings file on the emulated memory card cannot undo it. Uses the
# diagnostic Flycast in build/flycast-diag; its schedule.lua is put back to
# no steps when the window is closed.
param(
    [ValidateSet('CUSTOM1', 'CUSTOM2', 'CUSTOM3', 'CUSTOM4')][string]$Slot = 'CUSTOM1',
    [ValidateSet('Chris', 'Jill')][string]$Character = 'Chris',
    [switch]$SkipBuild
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
$line = & $nm $elf | Select-String -Pattern ' _g_costumeChoice$' | Select-Object -First 1
if (-not $line) { throw 'g_costumeChoice not found in the ELF' }
$address = [Convert]::ToUInt32(($line.Line -split ' ')[0], 16)
$who = if ($Character -eq 'Jill') { 1 } else { 0 }
$costume = 11 + [int]$Slot.Substring(6)      # s_extraCostumes: CUSTOM1 is costume 12
$button = if ($Character -eq 'Jill') { 'X' } else { 'Y' }

$schedule = Join-Path $diag 'schedule.lua'
@"
-- test_costume.ps1: direct boot as $Character in $Slot.
return function(k)
  local poke = {}
  for f = 30, 30 * 60, 30 do poke[f] = {{0x$('{0:x}' -f ($address + $who)), $costume}} end
  return {steps = {[2] = {k.$button, 0}, [900] = {0, k.$button}}, poke = poke, watch = {}}
end
"@ | Set-Content -Encoding ascii $schedule

Write-Output "Starting Flycast: $Character in $Slot. Close its window when done."
$process = Start-Process -FilePath (Join-Path $diag 'flycast.exe') -ArgumentList ('"' + $cdi + '"') -WorkingDirectory $diag -PassThru
$process.WaitForExit()
@'
-- No scripted input.
return function(k)
  return {steps = {}, poke = {}, watch = {}}
end
'@ | Set-Content -Encoding ascii $schedule
