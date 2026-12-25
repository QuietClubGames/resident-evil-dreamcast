@echo off
rem Copy Resident Evil 2's and 3's character files (and RE3's enemies) off
rem their Dreamcast disc images in Decomp RE1\RE2 and Decomp RE1\RE3, into
rem RE2\files and RE3\files, for the Blender add-on's "Open RE2/RE3 file"
rem button (Animation library). Double-click to run.
python "%~dp0dreamcast\tools\model\classic.py" pull "%~dp0..\RE3\track03.bin" "%~dp0..\RE3\files"
python "%~dp0dreamcast\tools\model\classic.py" pull "%~dp0..\RE2\Resident Evil 2 (US)(Disc 1)[RDC].cdi" "%~dp0..\RE2\files"
pause
