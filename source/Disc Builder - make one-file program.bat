@echo off
rem Makes the one-file Disc Builder to hand out: installer\onefile\RE1 Disc Builder.exe
rem Run this after "Build disc.bat" when the game program has changed.
python "%~dp0installer\make_bundle.py" || goto :end
python "%~dp0installer\make_onefile.py" || goto :end
explorer "%~dp0installer\onefile"
:end
pause
