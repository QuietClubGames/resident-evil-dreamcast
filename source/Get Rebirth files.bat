@echo off
rem Take REBIRTH MODE's files off the Deadly Silence cartridge image
rem (Decomp RE1\RE Deadly Silence\*.nds): the DS's additions to the rooms
rem (dreamcast\overrides\USA\Data\REBIRTH.BIN), the DS's Chris, Jill and
rem Rebecca and their weapons (dreamcast\overrides\USA\Costume\rebirth and
rem rbcloset), every one of the DS's own player moves
rem (dreamcast\overrides\USA\REBIRTH\*.ANM), and the DS's models for the rest
rem of the cast and the enemies (dreamcast\overrides\USA\REBIRTH\*.EMD).
rem The models are built on the PC game's files from the GOG copy, which also
rem gives the knife-fight rewards' item models (REBIRTH\RBITEMS.BIN). The
rem inventory screen's pictures (REBIRTH\RBINV.BIN) come from the melonDS
rem captures in dreamcast\overrides\sources\rebirth_ds; the DS's own item pictures for its
rem boxes, from the cartridge, are REBIRTH\RBICONS.BIN (a sheet of them to check:
rem dreamcast\overrides\sources\rebirth_ds\item_icons.png). The DS's footsteps
rem and its floors are REBIRTH\FTnnn.WAV and RBSTEPS.BIN. The puzzles: the
rem chest lock's, the clock's and the scale's pictures (REBIRTH\CH*.RAW,
rem CL*.RAW, SC*.RAW, CN*.RAW, VL*.RAW, SW*.RAW, PD*.RAW, NL*.RAW, FS*.RAW, GV*.RAW, RC*, CP*, DT*, LD*, from
rem captures), their sounds
rem (REBIRTH\STnnn.WAV) and what the DS adds to their rooms (RBPUZ.BIN and PZ*.BIN).
rem The DS rooms' own scene scripts that the game can run in place of ours
rem (REBIRTH\EV*.BIN; the people's moves they need go into REBIRTH\SN*.BIN).
rem How long the DS's voice lines last, for the scenes' waits (REBIRTH\RBVOXLEN.BIN).
rem When the DS closes each room message, for the scenes' waits too (REBIRTH\MT*.BIN).
rem The effects (blood, spit...) the DS's added enemies need in rooms that lack them (REBIRTH\FX*.BIN).
rem Double-click to run. Needs Python with Pillow.
set ROM=%~dp0..\RE Deadly Silence\Resident Evil - Deadly Silence (U)(WRG).nds
set GAME=F:\NonSteam\Resident Evil GOG\USA
rem First: which rooms Rebirth shows through the original cameras, as the DS does (REBIRTH\VIEWS.TXT and
rem REBIRTH\STAGEn\*.RDP, from the Director's Cut disc). The steps after it read the rooms through that list.
set DCDISC=%~dp0..\Resident Evil Directors Cut\Resident Evil - Director's Cut (USA).bin
python "%~dp0dreamcast\tools\ds\rebirth_views.py" "%DCDISC%" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_rooms.py" "%ROM%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_effects.py" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_players.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_cast.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_enemies.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_enemy_sounds.py" "%ROM%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_scenes.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_events.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_voice_lengths.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_message_times.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_scene_people.py" "%~dp0dreamcast\overrides\USA" "%GAME%"
python "%~dp0dreamcast\tools\ds\rebirth_items.py" "%GAME%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_inventory.py" "%~dp0dreamcast\overrides\sources\rebirth_ds" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_item_icons.py" "%ROM%" "%~dp0dreamcast\overrides\sources\rebirth_ds" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_steps.py" "%ROM%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_chest.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\chest" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_clock.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\clock" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_scale.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\scale" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_candles.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\candles" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_valve.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\valve" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_sword.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\sword" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_pad.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\pad" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_lock.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\lock" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_switches.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\switches" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_grave.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\grave" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_record.py" "%ROM%" "%~dp0dreamcast\overrides\sources\rebirth_ds\record" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_cpr.py" "%ROM%" "%~dp0dreamcast\overrides\sources\rebirth_ds\cpr\chris" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_cpr.py" "%ROM%" "%~dp0dreamcast\overrides\sources\rebirth_ds\cpr\jill" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_darts.py" "%ROM%" "%~dp0dreamcast\overrides\sources\rebirth_ds\darts" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_ladder.py" "%~dp0dreamcast\overrides\sources\rebirth_ds\ladder" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_puzzle_sounds.py" "%ROM%" "%~dp0dreamcast\overrides\USA"
python "%~dp0dreamcast\tools\ds\rebirth_puzzles.py" "%ROM%" "%GAME%" "%~dp0dreamcast\overrides\USA"
pause
