# Making models for the game in Blender

This is how to take a character or monster out of the game into Blender,
change it, and put it back as a costume (or, later, a new creature).
The tool is `dreamcast/tools/model/emdtool.py`; the Blender add-on below
runs it for you (by hand it runs in the Ubuntu (WSL) window).

## Building the disc

Double-click **Build disc.bat** in the re1-dreamcast folder (or press *Build
disc* at the top of the add-on's RE1 tab). A window shows the progress and
ends with DONE and where `RESIDENT EVIL 1.cdi` is, or with what stopped it.

## The easy way: the Blender add-on

Everything below can be done from inside Blender with the **RE1 add-on**,
no typing.

**Install it (once):** close Blender, then double-click **Install Blender
add-on.bat** in the re1-dreamcast folder. It finds Blender, installs the
add-on, switches it on, sets its two folders (the game's `USA` folder and
`dreamcast\overrides\USA`) and says DONE. Double-click it again whenever
the add-on changes (or press *Update add-on* in Blender and restart it).

**Use it:** press **N** in the 3D view and pick the **RE1** tab.

- **Bring in a character**: pick one from the list (Chris, Jill, Barry,
  Rebecca, the partners, every creature) and press *Bring into Blender*.
  (Or *File → Import → RE1 Model*.) The frame rate is set to 30 for you.
  *Outfit* under it picks the look: the game's own, any costume folder
  that dresses that character (Alice, DS Police, Nurse...), or an outfit
  kept in `dreamcast/outfits/` to work from (not on the disc) - the trial
  edition's grey dress for Jill is there. *Bring in holding it* uses the
  outfit too, with the outfit's own weapon files when it has them.
- **The checks** update as you work: triangles, vertices on no bone (with
  *Select them* and *Attach to nearest bone*), materials and textures.
  *Check for the game* tries the whole conversion and tells you the memory
  left, or exactly what is wrong.
- **Into the game**: choose a costume folder (CUSTOM ONE to FOUR) and press
  *Send to costume folder*, then build the disc. *Save as a game file...*
  writes the `.EMD` anywhere instead. Tick *Include my animations* to send
  your animations too.
- **Animations**: every animation with a play button, a box for your own
  label (saved with your .blend; a playable model's come filled in), a
  rest-pose button, and a copy button that makes a new animation from an
  existing one. *Contact sheet of animations* draws every animation at four
  moments into one picture, numbered, to find the one you want.
- **New human**: brings in the chosen character's skeleton and every
  animation, shows their body as a see-through guide (never exported), and
  gives you an empty *New body* to model, one vertex group per bone.
- **New creature**: a small skeleton (00_root, 01_body, 02_head, arms,
  legs) with a block on every bone, its own texture sheet and a first
  animation (anim_00, standing). Reshape, add or remove bones (keep the
  numbers running from 00), model, paint, animate. How it behaves in the
  game is code Claude writes.
- **Game look**: the texture's own pixels and flat light, as the game
  draws it. Press again for Blender's normal look.
- **Test in emulator** (Chris or Jill models): sends the model to the
  costume folder, builds the disc in a new window and opens Flycast
  straight into the game wearing it. Close Flycast when done.

- **Animation library**: under the animations, pick any character or
  creature (and, for a playable one, its own model or one of its weapon
  files) and press *Open*: its animations are listed, each with *Copy in*.
  A copy is matched bone by bone (by the NN_ numbers) as the same turn in
  the world, so it fits your body's proportions; the root's height is
  scaled to it. *Copy in as* -1 adds it as a new animation; a number puts
  it in place of that one (the old one is kept as old_anim_NN and not
  exported). Copy one in unchanged to reuse it, or edit the copy into
  something new. *Close library* tidies up; your copies stay.
- **New empty animation**: a completely new one of your own (the rest
  pose for a second, ready to pose and key).
- **Update add-on** (top of the tab, and in its preferences): installs the
  latest version from the re1-dreamcast folder; restart Blender after.
- **What's next**: a checklist under *Bring in* - model the body, give
  every part a bone, lay out the UVs, paint, the moves, check, try it in
  the game - ticked as each is done (painting and the moves by you, with
  *Done*), the next one open with its buttons.
- **Make quads** (Body parts): the game's triangles joined into four-sided
  faces where two make a fairly flat one (never across a texture edge or
  two bones), for easier seams and loops; saving splits them again.
- **Body parts**: *Colour by bone* paints the body in each bone's colour
  (pink: on no bone yet); in Edit Mode, select some of the body and click
  the part's name; *Assign every piece automatically* gives each separate
  piece to the bone it sits on; *Mirror sides* replaces one side with a
  mirror copy of the other, on its own bones, sharing pixels or not.
- **Start something new** (in *Bring in*): *Moves like* - any game
  character or creature (its skeleton, animations and behaviour in the
  game, no code needed) or *Something new* (two legs, four legs, eight
  legs, no legs, wings, or one bone to build from; an idle and a walk to
  start; its behaviour is code) - and *Body from* - its own body, nothing
  (its old body as a see-through guide), blocks, or another character's
  body fitted onto the skeleton part by part (a female zombie: moves like
  Zombie, body from Rebecca). *Add the usual moves* makes attack, hurt and
  die as empty, named animations.
- **Borrowed bodies keep their shape**: the skeleton's joints move to the
  body, its arms and legs turned into the creature's rest pose (a zombie's
  is arms out); *Body's own size* or *Skeleton's size* (as tall as it).
- **T-pose to model in** (top of Proportions): arms straight out, legs
  straight, to model and paint in; press again to put it back. Blender
  only - the game gets the model and its moves as always.
- **Proportions**: - / + for height, shoulder width, arm length, hip
  width, leg length and head size (both sides alike), and for one chosen
  part longer / shorter or thicker / thinner; bones and body move
  together, the feet stay on the floor, the animations still fit. *Fit
  bones to my body* moves each joint to where its part meets the one
  above it.
- **Controls** (*Add controls*): a ring on the floor that moves the whole
  body, a ring at each hand and foot that the limb follows when its switch
  is on (IK), a box at each knee and elbow for the bend, and a diamond the
  head looks at. Switch each limb on or off; the moves look the same
  either way. Blender only - the game gets the bones' moves as always.
- **Front**: every model faces -Y in Blender (numpad 1 shows its face);
  the game's own space is turned back when it is saved.
- **Bend test** (Animations) bends and twists every joint to show gaps;
  **Game colours** (Checks) shows the texture cut to the game's 255 colours
  a page.
- **Show in the model viewer** (Into the game): the model goes on the disc
  as TEST MODEL (Extras > Model Viewer > CREATURES,
  `Costume/CREATURE/CREATURE.EMD`); the disc is built and Flycast opens
  straight on it (`test_viewer.ps1`). A finished creature gets its own
  entry there and its own place in the game (code: ask Claude). The first
  is the **zombie technician** (ZOMBIE TECHNICIAN in the viewer), a woman
  made in Blender on the zombie's skeleton and moves: she waits in the
  laboratory's visual data room (B2, the slide room), which has no enemy in
  the original, and has her own voice, the zombie girl's cries from
  Resident Evil 2 on the Dreamcast.
- **Safety net**: whatever a send replaces is kept in
  `dreamcast/model_backups/`; *Undo the last send* and *Empty folder*.
- **Bones**: each bone starts at the joint its body part turns on and runs
  through that part (shoulder to elbow, waist up to the neck, ankle to the
  toes). They are drawn on top of the body so you always see them; *Bone
  names* labels them. Left is blue, right red, the middle yellow (Pose Mode).
- **Texture plan**: every model comes in with a plan of its texture sheet -
  a named area for each body part (both sides together where they share
  pixels) and the free areas - drawn over the UV editor (*Open the UV
  editor*). On Chris, Jill, Barry and Rebecca it also marks the weapon
  files' hand-and-gun pictures, which share the sheet; their sheets are
  nearly full. Type to change an area, *Add area* / *Remove area*, *Put
  selected faces in* an area (Edit Mode), *Put every part in its area* (a
  new body), and a warning with *Select them* for faces outside their
  areas. A New human's plan is the original's layout; a new creature's is
  a square per bone on the left page with the right page free.
- **The texture sheet's pages**: the check row warns about faces whose
  texture stretches across the sheet's middle line (the sheet is two
  128-pixel pages, each with its own 255 colours, and the game draws a
  triangle from one page) or off the sheet. *Select them* shows which;
  *Fit UVs into the two pages* moves each UV island wholly onto one page
  (best before painting: painted pixels do not move with the UVs).
- **Weapons (walking, running, aiming, firing)**: these moves are not in the
  character's own model but in the weapon files (`Players/Wxx.EMW`), one per
  weapon held - *No weapon* (W00 for Chris, W10 for Jill, W30 for Rebecca)
  has the empty-handed walk and run. Pick the weapon under the character
  and press *Bring in holding it*: the character holding that weapon, the
  file's moves as the actions (labelled: 2 walk, 3 run, 4 crouch, 5 raise
  the weapon, 6 on aiming and firing), and the right hand is the weapon's
  hand-and-gun part. Saving or sending to a costume folder writes that
  weapon file (tick *Include my animations* for your moves). A costume
  folder's own copy is used only while that costume is worn; to change the
  game's own, save it into `dreamcast/overrides/USA/Players/` under the
  same name.

The rest of this page is the same thing by hand, and the rules behind it.

## One-time setup

1. **Blender's frame rate.** The game's animations run at 30 frames a
   second; Blender starts new files at 24. Open Blender, go to
   *Output Properties* (the printer icon) → *Frame Rate* → **30**, then
   *File → Defaults → Save Startup File*. Do this before importing anything,
   or the animations come back slightly re-timed.
2. **A work folder**, e.g. `C:\Users\user\Documents\Decomp RE1\Models`.
   In WSL that is `/mnt/c/Users/user/Documents/Decomp RE1/Models`.

Every command below starts in the repo folder:

```
cd "/mnt/c/Users/user/Documents/Decomp RE1/re1-dreamcast"
G="/mnt/f/NonSteam/Resident Evil GOG/USA"
M="/mnt/c/Users/user/Documents/Decomp RE1/Models"
T=dreamcast/tools/model/emdtool.py
```

## The game's model files

All in `$G/ENEMY/`:

| File | Who |
|---|---|
| `CHAR10.EMD` | Chris (playable) |
| `CHAR11.EMD` | Jill (playable) |
| `CHAR12.EMD` | Barry (playable model) |
| `CHAR13.EMD` | Rebecca (playable) |
| `EM1020.EMD` / `EM1021.EMD` / `EM1023.EMD` | Chris / Jill / Rebecca as the partner the other scenario meets |
| `EM1022.EMD` | Barry in the story |
| `EM1000.EMD` ... | enemies (`EM1000` zombie, `EM1001` naked zombie, `EM1015` and so on) |

`python3 $T info "$G/ENEMY/CHAR12.EMD"` tells you a model's bones,
triangles, animations and texture size.

## 1. Out to Blender

A PC model:

```
python3 $T export "$G/ENEMY/CHAR12.EMD" "$M/barry.glb"
```

A Deadly Silence character, put on a PC character's skeleton (so it keeps
that character's animations). `list-ds` names the DS models; `em3200` is
the ninja Chris, `em3300` police Jill, `em3500` cheerleader Rebecca. Only
the DS's people work this way (their bones are named like the PC's); DS
monsters have skeletons of their own:

```
R="/mnt/c/Users/user/Documents/Decomp RE1/RE Deadly Silence/Resident Evil - Deadly Silence (U)(WRG).nds"
python3 $T list-ds "$R"
python3 $T export-ds "$R" em3200 "$G/ENEMY/CHAR10.EMD" "$M/ds_chris.glb"
```

In Blender: *File → Import → glTF 2.0*, pick the `.glb`. You get:

- an **armature** whose bones are named `00_chest`, `01_head`, `02_hips`
  ... (the number is what the game goes by - keep it);
- the **mesh**, with one vertex group per bone;
- the **texture sheet** on its material;
- every animation as an **action**: `anim_00`, `anim_01` ... Pick one in
  the *Action Editor* (Dope Sheet) to see it play.

## Quads, triangles and the texture sheet

Model in quads (or anything) as usual: the export turns every face into
triangles itself. What the game cares about is the texture:

- one sheet, 256x256 for the characters, made of **two 128-pixel-wide
  pages**; keep each UV island wholly on one side of the middle line (the
  add-on's check and *Fit UVs into the two pages* help);
- each page is reduced to **255 colours** of its own when it goes into the
  game (the add-on's *Game look* shows the pixels; strong gradients band a
  little);
- the PlayStation-era look comes from small, hand-placed UV islands with
  a little space between them - Blender's *UV > Pack Islands* with a
  margin, then *Fit UVs into the two pages*, gets you there.

## 2. Edit

What you can change freely:

- **Shape.** Move, add and delete geometry. A coat, a hat, different hair,
  a bigger build - all fine.
- **The texture.** Paint it in Blender's Texture Paint mode or any paint
  program (save the image back into the `.blend`, or as a PNG Blender
  uses). Keep the same size (256x256 for the characters).
- **UVs.** Unwrap and lay out as you like, within the one sheet.
- **Bone positions.** Longer legs, wider shoulders: move bones in Edit
  Mode. The animations then play on the new proportions.
- **Animations.** Change keys in an action, or make a new action and name
  it after the animation it replaces (see 4).

The game's rules (the tool checks them and says plainly what is wrong):

- **Every vertex follows exactly one bone.** New geometry must be in a
  vertex group: select it in Edit Mode, pick the bone's group in *Object
  Data Properties → Vertex Groups*, *Assign* (weight 1). Where a vertex has
  several groups, the strongest wins. There is no smooth bending: joints
  bend like the original game's.
- **Keep the bones**: same names, same parents. Don't add, remove or
  re-parent bones on a character - its animations and the game's code
  expect its skeleton. (New creatures are different: see 5.)
- **One material, one texture image.** Extra materials' images are ignored.
- **Size.** About 700 triangles is the original; the DS outfits are about
  1,100 and run fine. A playable model also has to fit the player's memory:
  the tool checks with `--player` and says how much room is left.

## 3. Back into the game

*File → Export → glTF 2.0*: format **glTF Binary (.glb)**, and under
*Animation* leave **Actions** chosen. Then:

```
python3 $T import "$M/barry_new.glb" "$G/ENEMY/CHAR12.EMD" "$M/CHAR12.EMD" --player
```

The second file is the model yours replaces - the tool takes from it what
the `.glb` does not carry. Add `--animations` to take the animations from
the `.glb` too (without it the model keeps the original's). It prints the
triangle count and the room left; anything wrong stops it with a message.

## 4. As a costume

Costumes live in `dreamcast/overrides/USA/Costume/<FOLDER>/`, named after
the file they replace. There are four folders for your own:
**`CUSTOM1` .. `CUSTOM4`** (CUSTOM ONE .. CUSTOM FOUR in the game).

| Put the file as | It dresses |
|---|---|
| `CHAR10.EMD` | Chris |
| `CHAR11.EMD` | Jill |
| `CHAR13.EMD` | Rebecca |
| `EM1020.EMD`, `EM1021.EMD`, `EM1023.EMD`/`EM102C.EMD` | the same character when they are the partner |

For example:

```
mkdir -p dreamcast/overrides/USA/Costume/CUSTOM1
cp "$M/CHAR10.EMD" dreamcast/overrides/USA/Costume/CUSTOM1/
```

Build the disc as usual. Choose it in *Extras → Costumes*; a folder only
appears for the characters it has files for. (Barry's costumes come with
the Extreme Battle work, when he becomes playable there.)

**Weapons.** While aiming, the game draws the hand and gun from the weapon
files (`Players/Wxx.EMW`), not from the body, so a costume with very
different hands shows the original hands while aiming. Ask Claude if a
costume needs its own weapon hands.

**Replacing an animation.** Name your action `anim_NN` with the number of
the one it replaces (look at the original's actions to find which is the
walk, the idle and so on) and import with `--animations`. An animation can
be longer or shorter than the original. The walking and running speeds
come from the original animation of the same number.

## 5. A new creature

A new model on an existing skeleton (the zombie technician: *Start
something new* > Moves like Zombie) is not a new creature to the game: it
goes on the disc as its own file (`Enemy/EM1018.EMD`) and is placed in a
room of its own as that kind of enemy. It never pushes a character out.

Build its skeleton in Blender with bones named `00_root`, `01_...`,
`02_...` (00 the only bone without a parent, numbers without gaps), its
mesh weighted one vertex to one bone, and its moves as actions `anim_00`,
`anim_01` ... Then:

```
python3 $T import "$M/creature.glb" "$G/ENEMY/EM1000.EMD" "$M/EM10XX.EMD" --new-skeleton
```

`--new-skeleton` builds the skeleton and every animation from the `.glb`;
the base model only lends its texture layout. The file is the creature's
body and moves - making it walk, attack and take hits is game code, which
Claude writes. Note down what each `anim_NN` is for (idle, walk, attack,
hurt, die ...) so the code can use them.

## Moves from Resident Evil 2 and 3

RE2's and RE3's animations can be copied onto RE1 characters.

1. Double-click **Get RE2 and RE3 files.bat** (in the re1-dreamcast folder)
   once. It copies the character files off your RE2 and RE3 Dreamcast disc
   images (and RE3's enemies) into `Decomp RE1\RE2\files` and
   `Decomp RE1\RE3\files`.
2. In Blender, with your model open: **Animation library > Open RE2/RE3
   file...** and pick a file - a player's `PL00.PLD` (RE3 Jill's moves),
   a weapon file `PL00Wxx.PLW` (walk, run and aim with that weapon), or an
   RE3 enemy `MOSSO\ROOM\EMD\EMxx.EMD`. Every set of moves in it comes in,
   played on a block figure beside your model.
3. Press play to watch one, then **Copy in** as with any library move. The
   bones are matched by body part, so the move fits your character's size.

An RE3 enemy file's last set (`EM10 set 2` for the zombie) is the
player's side of that enemy's attacks: being grabbed and bitten, shoving
it off, being pulled down. RE2's enemies are packed inside its room files
on the Dreamcast disc and cannot be opened yet; its players' files can.
The reader is `dreamcast/tools/model/classic.py`.

## Checking a round trip

`python3 dreamcast/tools/model/emdcompare.py A.EMD B.EMD` compares two
models part by part (bones, animations, mesh, texture). A model exported and
imported without changes comes back the same.
