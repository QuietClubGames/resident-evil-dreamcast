@echo off
rem Install or update the Blender add-on (close Blender first). Double-click to run.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0dreamcast\tools\model\install_blender_addon.ps1"
pause
