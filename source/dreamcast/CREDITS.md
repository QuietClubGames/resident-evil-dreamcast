# Third-party content on the Dreamcast disc

The disc image is built from the owner's own copy of the game plus the files
below, which are other people's work. None of them is stored in this
repository: they are copied from the builder's downloads into
`dreamcast/overrides/` (ignored by git) and put on the disc by
`dreamcast/port/build_live.sh`.

The Disc Builder (installer/) ships none of these: the player downloads them
from the pages named here and the Disc Builder recognises the files by size
and MD5 (installer/DiscBuilder/Mods.cs). Keep that list and this one in step.

Keep this list complete. Add an entry whenever a third-party file goes onto the
disc, and ask each author before sharing an image that contains their work.

## Costumes

| Costume | On disc | Author | Source |
|---|---|---|---|
| RE3 Jill | `USA/Costume/RE3/CHAR11.EMD` | SquidKamer | "RE3 Jill Costume", Nexus Mods, Resident Evil (1996), mod 42 |
| Regina | `USA/Costume/REGINA/CHAR11.EMD` | SquidKamer | "Regina from Dino Crisis", Nexus Mods, Resident Evil (1996), mod 39 |
| HUNK | `USA/Costume/HUNK/CHAR10.EMD` | SquidKamer | "HUNK", Nexus Mods, Resident Evil (1996), mod 29 |
| Chris, Saturn outfit | `USA/Costume/SATURN/CHAR10.EMD` | JohnRambo787HulkingMenace | "Chris Redfield Saturn outfit - Recreation", Nexus Mods, Resident Evil (1996), mod 94 (the archived v5.2b file) |

The Director's Cut costumes in `USA/Costume/DC/` are not a mod: they are the
models from the owner's own Resident Evil: Director's Cut disc. Likewise the
Deadly Silence outfits in `USA/Costume/DSNINJA/`, `USA/Costume/DSPOLICE/` and
`USA/Costume/DSCHEER/` are converted by `dreamcast/tools/ds/costume.py` from the owner's own Resident
Evil: Deadly Silence cartridge.

## Weapons

| File | On disc | Author | Source |
|---|---|---|---|
| Chris's shotgun | `USA/Players/W03.EMW` | LeigiBoy | "Chris Shotgun Texture fix", Nexus Mods, Resident Evil (1996), mod 105 |
| Minimi and Mac 10 | `USA/Players/W08.EMW`, `USA/Players/W18.EMW` | JohnRambo787HulkingMenace | "PC Exclusive Weapon fix and Improvement" (Mod_PCWeaponFix), Nexus Mods, Resident Evil (1996), mod 106 |

Jill's shotgun (`USA/Players/W13.EMW`) is the game's own file with 22
triangles repointed by this project; it contains no third-party work.

`dreamcast/tools/make_weapon_sheets.py` writes per-character copies of some
weapon files with a few triangles repointed (`USA/Players/W08J.EMW`,
`W08R.EMW`, `W18C.EMW`, `W11R.EMW`, `W13R.EMW`, `W15J.EMW`, `W15R.EMW`). The
MINIMI and Mac 10
copies are derived from JohnRambo787HulkingMenace's files above; the
knife's and the flamethrower's are the game's own, and the shotgun's this
project's own fix of it.

## Artwork supplied by the owner

The status-screen portraits (`USA/Data/Statface.tim`), the eight results
pictures (`USA/Data/RANK*.PIX`) and the menu alphabet (`USA/Data/MENUFONT.TIM`)
were supplied by the disc's owner. Their sources are the owner's to record
here.
