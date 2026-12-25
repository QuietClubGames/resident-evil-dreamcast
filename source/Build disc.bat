@echo off
rem Build the Dreamcast disc (RESIDENT EVIL 1.cdi). Double-click to run.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0dreamcast\tools\build_disc.ps1"
