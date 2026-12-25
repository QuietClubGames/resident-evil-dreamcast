@echo off
rem Load every room of the game in the off-screen emulator and write "Room sweep report.md".
rem Double-click to run. It takes several hours (leave it overnight); the emulator window stays
rem off the screen. If it is stopped, running it again carries on where it was.
rem It tests the disc as last built (Build disc.bat). Do not build a disc while it runs.
cd /d "%~dp0build\flycast-diag"
echo Room sweep: every room, Original / Arrange / Rebirth, Chris and Jill.
echo This takes several hours. Close this window to stop; run it again to carry on.
echo.
python roomsweep.py %*
echo.
if exist "%~dp0..\Room sweep report.md" start "" "%~dp0..\Room sweep report.md"
pause
