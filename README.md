# Resident Evil for Dreamcast: Disc Builder (demo)

<img src="images/builder-main.png" alt="The Disc Builder" width="300" align="right">

The original 1996 *Resident Evil*, running on a Sega Dreamcast.

The Disc Builder is a small Windows program. You show it where **your own copies** of the games are, press **Build Disc**, and it makes a Dreamcast disc image (`.cdi`) that you can put on a GDEMU or burn to a CD-R.

**[Download the Disc Builder](../../raw/downloads/RE1-Disc-Builder.exe)** (Windows, 84 MB)

> **This is a demo of an unfinished project, not a finished product.** Expect bugs. The Battle Game in particular is still a work in progress, and some menu entries are locked. See [Known problems](#known-problems).

<br clear="right">

## Please read first

- **This is an unofficial fan project.** It is not made, endorsed, sponsored or supported by Capcom.
- **We do not own Resident Evil.** *Resident Evil*, *Biohazard* and everything in them (names, characters, story, artwork, music, voices and films) belong to CAPCOM CO., LTD. We claim no rights to any of it.
- **No game is included.** The download does not contain the games' rooms, models, pictures, voices or films. The Disc Builder reads those from your own copies when you build your disc. Without your own copy of the PC game it cannot build anything.
- **You must provide your own games.** Use only copies that you own. Please don't ask where to get them, and please don't share the discs you build.
- **Free and non-commercial.** It is not for sale and comes with no warranty. Use it at your own risk.

## What you need

- A PC with **Windows 10 or 11 (64-bit)** and about **2 GB of free space**. Nothing needs installing.
- Your own copy of the **PC game**. This is the only one that is required.
- Up to three more games. Each is optional, and each one adds something to your disc.

The Disc Builder checks the ID stored inside each file, so file names don't matter. It only accepts the exact versions below.

| Your game | Exact version | How to give it to the builder | What it puts on your disc |
|---|---|---|---|
| **Resident Evil** (PC)<br>**Required** | The [GOG release](https://www.gog.com/en/game/resident_evil), installed in English | The folder the game is installed in. The builder uses the `USA` folder inside it. | The whole game (Original mode), plus the Nurse, Zero and Agent outfits made for this project |
| **Resident Evil: Director's Cut** (PlayStation)<br>Optional | USA, ID `SLUS-00551` | A disc image: `.bin` with its `.cue`, or `.iso` | Arrange mode and the Director's Cut outfits |
| **Resident Evil 3: Nemesis** (Dreamcast)<br>Optional | USA, ID `T1220N` (tested with V1.000) | A disc image: `.gdi` with its track files, or `.cdi` | Grab escape, injury movement, and the VMU and memory card pictures |
| **Resident Evil** (Sega Saturn)<br>Optional | USA, ID `T-1221H` (tested with V1.002) | A disc image: `.bin` with its `.cue` | The Battle Game and the Saturn's Ticks |

Versions that will **not** work:

- **PlayStation:** the first 1996 release (`SLUS-00170`) is not the Director's Cut and is refused. The Dual Shock Ver. (`SLUS-00747`) and the European and Japanese discs are not accepted.
- **Dreamcast Resident Evil 3:** only the American disc. European and Japanese ones are refused.
- **Saturn:** only the American disc. European and Japanese ones are refused.
- **Compressed files** (`.zip`, `.7z`, `.chd`) can't be read. Extract them first.

The PC game has only been tested with the GOG release. Other PC copies with the same English files are accepted, but they are untested.

<p align="center"><img src="images/builder-versions.png" alt="The Which versions screen" width="520"></p>

## What each game adds

**The PC game (required)**

- **Original mode:** the 1996 game, with Chris and Jill's full stories.
- **Three new outfits made for this project:** Nurse and Zero for Rebecca, Agent for Barry.
- **Game Options and Extras:** see [What's on the disc](#whats-on-the-disc).

**Director's Cut (PlayStation)**

- **Arrange mode:** the Director's Cut's remixed game, with new camera angles and different items and enemies.
- **Director's Cut outfits** for Chris, Jill and Rebecca.

**Resident Evil 3 (Dreamcast)**

- **Grab escape:** struggle free when an enemy grabs you, as in Resident Evil 3.
- **Injury movement:** your character limps when hurt.
- **VMU and memory card pictures:** pictures on the VMU's screen and on the memory card screen.

**Resident Evil (Saturn)**

- **Battle Game:** the Saturn's bonus mode. Fight room to room against the clock. It is still a work in progress.
- **Ticks:** the Saturn's extra enemy, with its own cries. The Enemy Variety option decides how often Saturn variants appear.

Anything you leave out simply shows as locked in the game's menus.

## How to build your disc

**1. Download and run it.** [Download the Disc Builder](../../raw/downloads/RE1-Disc-Builder.exe) and double-click `RE1-Disc-Builder.exe`. The first time, Windows may say "Windows protected your PC" because the program isn't signed. Click **More info**, then **Run anyway**.

**2. Show it your games.** Click **Look in a folder for all of them** and choose the folder (or the whole drive) your games are in. Or click one game's box and choose the folder that game is in. Each box then says:

- **Found:** the right version, ready to use.
- **Add:** not given yet.
- **Wrong version:** it found the game, but not the version it needs. The box says why.

**3. Check the list.** "On your disc" shows what your games will put on the disc.

**4. Build.** Press **Build Disc**, choose where to save the disc, and press **Build**. It usually takes 5 to 15 minutes.

<p align="center">
<img src="images/builder-build.png" alt="Choosing where to save the disc" width="420">
<img src="images/builder-building.png" alt="Building the disc" width="420">
</p>

**5. Done.** You now have a `.cdi` file of about 720 MB with everything on it.

## Playing it

- **GDEMU or another drive replacement:** copy the `.cdi` to your SD card the way you do for any other game.
- **CD-R:** burn the `.cdi` to an 80-minute CD-R with a program that burns Dreamcast CDI images.
- **Emulator:** it also runs in Flycast.

You need a VMU (memory card) to save. The demo has been tested on a real Dreamcast and in Flycast.

## What's on the disc

Screenshots were taken in the Flycast emulator, from a disc made by the Disc Builder with all four games.

| | |
|---|---|
| <img src="images/game-title.png" alt="Title screen"> | <img src="images/game-modes.png" alt="Mode select"> |
| The title screen | Original and Arrange mode |
| <img src="images/game-hall.png" alt="The main hall"> | <img src="images/game-dining.png" alt="The dining room"> |
| The main hall | The dining room |
| <img src="images/game-status.png" alt="Status screen"> | <img src="images/game-options.png" alt="Game Options"> |
| The status screen | Game Options |

### Game Options

Game Options sits beside the modes when you start a new game. It covers difficulty, enemy variety, which handgun Arrange mode uses, normal or fast doors, saving with ink ribbons or freely, how items are discarded, injury movement, grab escape, blood colour and portrait style.

### Battle Game (needs the Saturn disc)

A work in progress: it starts and plays, but it is not finished.

| | |
|---|---|
| <img src="images/battle-title.png" alt="Battle Game title"> | <img src="images/battle-room.png" alt="Battle Game"> |

### Extras

Costumes, a model viewer, an art gallery, a movie theater, a sound test and credits.

| | |
|---|---|
| <img src="images/extras-menu.png" alt="Extras menu"> | <img src="images/viewer-tick.png" alt="The Tick in the model viewer"> |
| The Extras menu | The Saturn's Tick in the model viewer |
| <img src="images/costume-nurse.png" alt="Nurse outfit"> | <img src="images/costume-zero.png" alt="Zero outfit"> |
| Rebecca: Nurse | Rebecca: Zero |
| <img src="images/costume-agent.png" alt="Agent outfit"> | <img src="images/costume-directors-cut.png" alt="Director's Cut outfit"> |
| Barry: Agent | Chris: Director's Cut (needs that disc) |

## Known problems

This is a demo, so please expect rough edges.

- **There are still bugs** in the main game. If you find one, please open an issue here and say which mode you were playing, which room you were in and what happened.
- **The Battle Game is a work in progress.**
- **In-game cutscenes can't be skipped yet.** The films can.

### Not in this demo

These show in the menus but are locked. They are unfinished and are not part of this release:

- Rebirth mode
- Extreme Battle
- Knife Master
- The 1995 Prototype option

## If something goes wrong

- **"Windows protected your PC":** click **More info**, then **Run anyway**.
- **A box says "Wrong version":** read the line under the game's name. It says which version it found and which one it needs.
- **"That isn't a game the Disc Builder knows":** the file isn't one of the four games above, or it is a version the builder doesn't recognise. **Which versions?** lists what it takes.
- **A game isn't found:** make sure the disc image is extracted, and that a `.bin` has its `.cue` (or a `.gdi` has its track files) in the same folder.
- **The build fails:** the details are saved in `last build.txt`, in the folder `%LOCALAPPDATA%\RE1 Disc Builder`. Please include that file if you report a problem.

**Removing it:** delete the Disc Builder program, then delete the folder `%LOCALAPPDATA%\RE1 Disc Builder`. That folder holds the program's helper files and remembers where your games are. Nothing else is installed.

## Credits and licences

- **Dreamcast port, Disc Builder, new outfits and menu artwork:** QuietDev.
- **The game program** is built from the [Resident Evil 1 for PC Decompilation](https://github.com/ecruells/resident-evil-pc-decomp) project, which is shared under the GNU General Public License, version 3. The source code of this Dreamcast version is in the [`source`](source) folder of this repository, under the same licence.
- **[KallistiOS](https://github.com/KallistiOS/KallistiOS)**, the Dreamcast system library, by the KOS team, under the KOS License.
- **cdi4dc** (from img4dc by SiZiOUS) writes the disc image. GPL 3; its source code is packed inside the program.
- **Python** and **Pillow** run the conversion tools. **.NET** runs the Disc Builder.

The full licence texts are in the [`licenses`](licenses) folder.

*Resident Evil* and *Biohazard* are trademarks of CAPCOM CO., LTD. All other trademarks belong to their owners.
