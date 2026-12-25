@echo off
rem Take Master of Knifing's files off the Deadly Silence cartridge image
rem (Decomp RE1\RE Deadly Silence\*.nds) into dreamcast\overrides\USA\KNIFE:
rem the five stage pictures and their cut-outs, the fight records, and the
rem enemies and the first-person arm with their knife-fight animations (as
rem PC-format models, on the PC game's skeletons from the GOG copy), and
rem the fights' sounds (those the PC game does not have already).
rem Double-click to run. Needs Python with Pillow.
set ROM=%~dp0..\RE Deadly Silence\Resident Evil - Deadly Silence (U)(WRG).nds
set GAME=F:\NonSteam\Resident Evil GOG\USA
python "%~dp0dreamcast\tools\ds\knifing.py" "%ROM%" "%~dp0dreamcast\overrides\USA\KNIFE"
python "%~dp0dreamcast\tools\ds\knife_models.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA\KNIFE"
python "%~dp0dreamcast\tools\ds\knife_sounds.py" "%ROM%" "%~dp0dreamcast\overrides\USA\KNIFE"
python "%~dp0dreamcast\tools\ds\knife_fx.py" "%ROM%" "%~dp0dreamcast\overrides\USA\KNIFE"
python "%~dp0dreamcast\tools\ds\knife_music.py" "%ROM%" "%~dp0dreamcast\overrides\USA\Sound"
python "%~dp0dreamcast\tools\ds\knife_screens.py" "%~dp0dreamcast\overrides\sources\knife_ds" "%~dp0dreamcast\overrides\USA\KNIFE" "%GAME%"
pause
