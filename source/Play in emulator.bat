@echo off
rem Play the disc as last built (Build disc.bat) in Flycast, in an ordinary window with sound.
rem Double-click to run. This is its own copy of the emulator (build\flycast-play) with its
rem own memory card, so playing here never touches the test emulator the room sweep uses.
rem Keys: arrows = d-pad, Space = A, Z = B, X = X, C = Y, Enter = Start. A plugged-in
rem controller works too. F11 toggles full screen, Tab fast-forwards, Escape opens Flycast's menu.
set DISC=%~dp0dreamcast\port\build\live\RESIDENT EVIL 1.cdi
if not exist "%DISC%" (
  echo No disc yet - run Build disc.bat first.
  pause
  exit /b 1
)
start "" /D "%~dp0build\flycast-play" "%~dp0build\flycast-play\flycast.exe" "%DISC%"
