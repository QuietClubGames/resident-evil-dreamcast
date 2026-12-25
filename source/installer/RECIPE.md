# What goes on the disc, and where each piece comes from

Written 3 Dec 2026 for the Disc Builder (step 2 of 7). Every file the Dreamcast
disc carries is in one of three kinds:

- **Ours to share** - the game program and art the owner made. These ship inside
  the Disc Builder.
- **Made on the user's computer** - converted by one of the project's tools from
  a game the user owns. Nothing of these ships; the Disc Builder runs the tool.
- **To settle** - made by hand (mostly in Blender) from another game's files, so
  neither of the above yet. Listed at the end with what each needs.

The disc is today: the game program (`1ST_READ.BIN`, `IP.BIN`), the GOG game's
USA folder copied as it is, and `dreamcast/overrides/USA` (1,931 files) laid
over it (`dreamcast/port/build_live.sh`). The map below was made by matching
every file there against the tools that write it
(`Research/Session_Tools/2026-11/override_sources.py`).

## Ours to share

| What | Files | Made by |
|---|---|---|
| The game program | `1ST_READ.BIN`, `IP.BIN` | `Build disc.bat` (our code) |
| Menu font | `Data/MENUFONT.TIM`, `CONFFONT.TIM` | `make_menu_font.py` from `sources/menu_alphabet*.png` |
| Game Config, Game Options, Battle Options backgrounds | `Data/CONFIGBG.PIX`, `OPTIONBG.PIX`, `BATTLEBG.PIX`, `SELCARDB.TIM` | `make_config_assets.py`, `make_options_assets.py` from `sources/config/` |
| Extras menu | `Data/EX*.PIX`, `EX*.TXT`, `EXTRASBG.PIX` | `make_extras_assets.py` from `sources/extras/` |
| Extreme Battle menu | `Data/EXLOGO.TIM`, `EXSEL*.TIM` | `make_extreme_assets.py` from `sources/extreme/` |
| Memory card screen, VMU icons and screen | `Data/CARDBG.PIX`, `CARDVMU.TIM`, `SAVE*.BIN`, `SYSICON.BIN`, `VMUSCR.BIN` | `make_card_assets.py`, `make_vmu_icon.py`, `make_vmu_screen.py` |
| Battle Game title | `BATTLE/...` title files | `make_battle_title.py` from `sources/battle_title/` |
| The female zombie (lab) | `Enemy/EM1018.EMD` (to check) | the owner's Blender model |

Some of these tools also read a picture from the GOG game (the card screen's
RE3 frame, the results screen's backdrop): those run on the user's computer too,
with our pictures shipped as their input.

## Made on the user's computer

| Game | What | Tool (as run today) | Output |
|---|---|---|---|
| GOG PC | The whole game | copied as it is | `USA/...` |
| GOG PC | Status-screen portraits | `make_statface.py` (GOG `Data/Statface.tim` + `sources/*.png`) | `Data/Statface.tim`, `STATFAC*.TIM` |
| GOG PC | Character select cards | `make_select_cards.py` | `Data/Select_b.tim` |
| GOG PC | Graded results pictures | `make_results_assets.py` (GOG `Data` + `sources/results/`) | `Data/EN07R.TIM`, `RANK*.PIX` |
| GOG PC | Weapon sheets | `make_weapon_sheets.py GAME OUT` | `Players/CHAR1?W.TIM`, `W*.EMW` |
| GOG PC | Pit view (room 309) | `make_pit_view.py` | `Data/PITVIEW.TIM`, `PITMASK.TIM` |
| GOG PC | Extras' film stills | `make_extras_assets.py` (a frame halfway into each GOG film, with ffmpeg - ffmpeg ships too) | `Data/EXMOV0-6.TIM` |
| GOG PC | Barry and Wesker as players (Extreme Battle) | `model/make_extreme_people.py GAME OUT` | `Enemy/CHAR12.EMD`, `Costume/XWESKER/` |
| Director's Cut | Director's Cut mode (rooms, views, masks, items, handgun) | `dc/arrange.py DISC GAME OUT` | `ARRANGE/...` (353 files), `Data/ITEM_ALL.PIX`, `Item_m2/I*.IVM`, `Players/W0F/W1F/W3F` |
| Bio Hazard or Saturn | File pictures | `jp_file_pictures.py DISC OUT` | `Item_m2/FILEI*.TIM` |
| Saturn | Battle Game | `saturn/battle.py TRACK1 GAME OUT` | `BATTLE/...` |
| Saturn | Ticks' sounds | `saturn/sound.py DISC tick OUT` | `Sound/tk_*.wav` |
| RE3 | Grab escapes | `make_grab_moves.py GAME RE3_FILES OUT` (after `model/classic.py pull`) | `Players/GRAB*.EMR`, `Enemy/GRABZ.EMR` |
| RE3 | Injury movement | `make_injury_moves.py GAME RE3_PLD OUT` | `Players/INJURY*.EMR` |
| 1995 prototype | Prototype enemy looks | `make_prototype_enemies.py BIN GAME OUT` | `Enemy/proto/`, `Enemy/purple/` |
| Deadly Silence | Rebirth | `Get Rebirth files.bat` (30 tools) | `REBIRTH/...`, `Data/REBIRTH.BIN`, `Costume/rebirth`, `rbcloset` |
| Deadly Silence | Master of Knifing | `Get Master of Knifing files.bat` | `KNIFE/...`, `Sound/kf_*.wav` |
| Deadly Silence | Barry's and Wesker's grunts (Extreme Battle) | `ds/extreme_grunts.py` | `Sound/Barry0?.wav`, `Wesker0?.wav` |
| Deadly Silence | DS costumes | `ds/costume.py ROM GAME OUT` | `Costume/DSCHEER`, `DSNINJA`, `DSPOLICE` |

## To settle (questions for the owner)

1. **Costumes made by hand.** `ALICE`, `NURSE`, `ZERO`, `REGINA`, `COCKTAIL`,
   `AGENT`, `HUNK`, `CREATURE`, `CLOSET`, `CLOSET2`, `RE3`, `SATURN`, `DC` were
   made in Blender, several from other games' models (Hunk: RE2, Jill: RE3,
   Regina: Dino Crisis, Chris: the Saturn, the Director's Cut outfits). Each
   needs either a tool that remakes it from the user's game, or a decision that
   it ships as the owner's own work. Dino Crisis is not one of the Disc
   Builder's games yet.
2. **Sounds taken by hand.** `Sound/fz_*.wav` (the female zombie's voice, RE2)
   were cut out by hand - a small tool can do it from RE2 disc 1.
   `Sound/sat_*.wav`, `bgm_24_battle.wav`, `ex_*.wav` come from the owner's
   recordings of the Saturn's music (`saturn/battle_music.py`) - the Disc
   Builder would need to record or convert them from the Saturn disc itself.
3. **Captures from the DS emulator.** Rebirth's puzzle screens, its status
   screen and Master of Knifing's screens are built from screenshots kept in
   `overrides/sources/rebirth_ds` and `knife_ds`. Screenshots of the DS game
   can't ship; each would need to be rebuilt from the cartridge's own pictures.
   (Rebirth and Master of Knifing are "coming later", so this can wait.)
4. Not yet traced to a tool: `Data/STATFACW.TIM`, `STATFAWB.TIM` (status
   portraits, probably `make_options_assets.py`) and `Enemy/EM1016/1116`
   (Director's Cut models - probably `arrange.py`). To be read in step 3.

## The first release (Original + Director's Cut + extra costumes)

Needs: the program; the GOG folder; "ours" above; the GOG-made rows; `arrange.py`
on the Director's Cut; and an answer to question 1 for the costumes that go in.
Everything else waits for its mode.
