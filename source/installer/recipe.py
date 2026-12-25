"""recipe.py: make the disc's added files from the user's own games (step 5 of 7).

    python recipe.py JOB.json

Run by the Disc Builder with its bundled Python. JOB.json gives
    games  {slot: path} - the files the Disc Builder found ("gog" is the PC
           game's USA folder; disc games are a .cue / .gdi / .bin / .iso)
    modes  the ticked ids ("orig", "arr", "cos", "pics", ...)
    app    the Disc Builder's folder (tools/, ours/, python/)
    work   an empty folder to make everything in

It lays out WORK/overrides/USA and WORK/overrides/sources exactly as the
owner's dreamcast/overrides is laid out, so every tool runs unchanged with the
same arguments the owner uses (installer/RECIPE.md says which is which).
The Disc Builder then writes the disc from the PC game + WORK/overrides/USA.

It prints "STEP i n what" before each step, "FAIL what went wrong" if one
fails (and stops), and "DONE" at the end.
"""
import json
import os
import re
import shutil
import subprocess
import sys

job = json.load(open(sys.argv[1], encoding='utf-8'))
GAMES = job['games']
MODES = set(job['modes'])
APP = job['app']
WORK = job['work']
TOOLS = os.path.join(APP, 'repo', 'dreamcast', 'tools')
OV = os.path.join(WORK, 'overrides')
USA = os.path.join(OV, 'USA')
SOURCES = os.path.join(OV, 'sources')
GOG = GAMES.get('gog')


class Fail(Exception):
    pass


def track1(path):
    """The data track of a disc the user gave: a .cue's first FILE, a .gdi's
    track 3, or the file itself."""
    ext = os.path.splitext(path)[1].lower()
    if ext not in ('.cue', '.gdi'):
        return path
    folder = os.path.dirname(path)
    names = []
    for line in open(path, encoding='latin-1'):
        if ext == '.cue':
            m = re.match(r'\s*FILE\s+"(.+?)"', line, re.I)
            if m:
                names.append(m.group(1))
        else:
            m = re.match(r'\s*\d+\s+\d+\s+\d+\s+\d+\s+("(.+?)"|(\S+))', line)
            if m:
                names.append(m.group(2) or m.group(3))
    pick = names[0] if ext == '.cue' else (names[2] if len(names) > 2 else None)
    if not pick:
        raise Fail('Could not read the track list in ' + path)
    return os.path.join(folder, pick)


def tool(*args):
    """Run one of the project's tools with the bundled Python; stop on failure."""
    # This Python ignores PYTHONPATH and doesn't put the script's folder on the
    # search path (its ._pth file keeps it apart from any other Python), so the
    # folder is put there here, as a plain "python tool.py" would.
    script = os.path.join(TOOLS, args[0])
    cmd = [sys.executable, '-c', RUN, script] + [str(a) for a in args[1:]]
    print('  $ ' + ' '.join('"%s"' % c if ' ' in c else c for c in [script] + cmd[4:]), flush=True)
    r = subprocess.run(cmd, cwd=WORK, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       encoding='utf-8', errors='replace', env=dict(os.environ, PYTHONIOENCODING='utf-8'))
    for line in r.stdout.splitlines():
        print('    ' + line, flush=True)
    if r.returncode != 0:
        last = [l for l in r.stdout.splitlines() if l.strip()][-1:] or ['(no message)']
        raise Fail('%s stopped: %s' % (args[0], last[0]))


RUN = ('import os, runpy, sys; s = sys.argv[1]; sys.argv = sys.argv[1:]; '
       'sys.path.insert(0, os.path.dirname(s)); runpy.run_path(s, run_name="__main__")')


def gog_file(*parts):
    """A file in the PC game, matched without regard to case."""
    path = GOG
    for p in parts:
        hit = [n for n in os.listdir(path) if n.lower() == p.lower()]
        if not hit:
            raise Fail('The PC game has no %s (%s)' % ('/'.join(parts), GOG))
        path = os.path.join(path, hit[0])
    return path


# ---- the steps ----

def setup():
    os.makedirs(USA, exist_ok=True)
    shutil.copytree(os.path.join(APP, 'ours', 'sources'), SOURCES)
    ready = os.path.join(APP, 'ours', 'USA')            # finished files made only from our own art
    if os.path.isdir(ready):
        shutil.copytree(ready, USA, dirs_exist_ok=True)
    if 'alice' not in MODES:                            # her dress bending, only with her
        shutil.rmtree(os.path.join(USA, 'Costume', 'ALICE'), ignore_errors=True)
    mods = os.path.join(WORK, 'mods')                    # the mods the player added (the Disc Builder put them here)
    if os.path.isdir(mods):
        shutil.copytree(mods, USA, dirs_exist_ok=True)


def own_models():
    """The owner's models, put together from their patches and the player's
    own files (dreamcast/tools/patchfile.py checks each against its MD5)."""
    sys.path.insert(0, TOOLS)
    import patchfile
    patches = os.path.join(APP, 'ours', 'patches')
    trial = None
    for rel, bases in json.load(open(os.path.join(patches, 'patches.json'), encoding='utf-8')).items():
        if rel.startswith('Costume/') and 'cos' not in MODES and not (rel.startswith('Costume/COCKTAIL/') and 'dress' in MODES):
            continue
        if rel.startswith('Costume/COCKTAIL/') and 'dress' not in MODES:
            continue
        if rel == 'Enemy/EM1018.EMD' and 'voice' not in MODES:
            continue
        # Alice, the Blender test creature and the purple Hunter go on only
        # with their own modes (none of them is in the demo, 11 Dec 2026).
        if rel.startswith('Costume/ALICE/') and 'alice' not in MODES:
            continue
        if rel.startswith('Costume/CREATURE/') and 'creature' not in MODES:
            continue
        if rel.startswith('Enemy/purple/') and 'purple' not in MODES:
            continue
        data = []
        for b in bases:
            kind, name = b.split(':', 1)
            if kind == 'gog':
                data.append(open(gog_file(*name.split('/')), 'rb').read())
            else:
                if trial is None:
                    from jp_file_pictures import Disc
                    trial = Disc(track1(GAMES['trial']))
                files = trial.files()
                if name not in files:
                    raise Fail('The trial disc has no ' + name)
                data.append(trial.read(*files[name]))
        try:
            out = patchfile.apply(open(os.path.join(patches, rel + '.pat'), 'rb').read(), data)
        except SystemExit as e:
            raise Fail('%s: %s' % (rel, e))
        os.makedirs(os.path.dirname(os.path.join(USA, rel)), exist_ok=True)
        open(os.path.join(USA, rel), 'wb').write(out)
        print('  made ' + rel, flush=True)


DATA = os.path.join(USA, 'Data')
BIN = os.path.join(APP, 'bin')


def src(*parts):
    return os.path.join(SOURCES, *parts)


# Each command below is the one the owner's files were made with; the result
# was checked byte for byte against dreamcast/overrides/USA on 3 Dec 2026.

def pc_pictures():
    """Status portraits, select cards, results pictures and the Game Options
    card copy, over the PC game's own sheets."""
    os.makedirs(DATA, exist_ok=True)
    # Portraits: Chris, Jill and Rebecca first, then Barry (centred) over that.
    first = os.path.join(WORK, 'statface_before_barry.tim')
    tool('make_statface.py', '--original', gog_file('Data', 'Statface.tim'), '--chris', src('chris.png'),
         '--jill', src('jill.png'), '--rebecca', src('rebecca.png'), '--output', first)
    tool('make_statface.py', '--original', first, '--id2', src('barry.png'), '--anchor', '0.5',
         '--output', os.path.join(DATA, 'Statface.tim'))
    # Wesker (Extreme Battle) in Chris's cell of that sheet.
    tool('make_statface.py', '--original', os.path.join(DATA, 'Statface.tim'), '--chris', src('wesker.png'),
         '--output', os.path.join(DATA, 'STATFACW.TIM'))
    # The select cards with the owner's photos; the PC's own cards kept as
    # SELCARDB for PORTRAITS = TYPE B.
    tool('make_select_cards.py', 'build', gog_file('Data', 'Select_b.tim'), src('select'),
         os.path.join(DATA, 'Select_b.tim'))
    shutil.copyfile(gog_file('Data', 'Select_b.tim'), os.path.join(DATA, 'SELCARDB.TIM'))
    tool('make_results_assets.py', '--data', gog_file('Data'), '--pictures', src('results'), '--output', DATA)


def extras_menu():
    """The Extras menu: backgrounds, credits, the films' list and stills
    (moviestill instead of ffmpeg), the sound test's lists, the PC's closet
    outfits."""
    os.makedirs(DATA, exist_ok=True)
    tool('make_extras_assets.py', '--background', src('extras', 'background.png'),
         '--room', src('extras', 'office.png'), '--frame', gog_file('Data', 'JOPT06.TIM'),
         '--movies', src('extras', 'movies.txt'), '--credits', src('extras', 'credits.txt'),
         '--alphabet', src('menu_alphabet.png'), '--game', GOG,
         '--stills', os.path.join(BIN, 'moviestill.exe'), '--output', DATA)


def weapon_sheets():
    """Each character's weapon sheet and fitted weapon copies, over the PC's
    weapons, the weapon fixes shipped in ours/USA/Players and, when the
    Director's Cut step ran, its handgun (sources/dc)."""
    os.makedirs(os.path.join(OV, 'sources', 'dc'), exist_ok=True)
    tool('make_weapon_sheets.py', GOG, USA)


def director_cut():
    tool('dc/arrange.py', track1(GAMES['dc']), GOG, USA)


# The Director's Cut outfits are that disc's own files, copied as they are
# (checked identical to the owner's Costume/DC on 3 Dec 2026).
DC_COSTUME = {'CHAR10.EMD': 'EM1032.EMD', 'CHAR11.EMD': 'EM1033.EMD', 'CHAR13.EMD': 'EM1035.EMD',
              'EM1020.EMD': 'EM1040.EMD', 'EM1021.EMD': 'EM1041.EMD', 'EM1023.EMD': 'EM1043.EMD',
              'EM102C.EMD': 'EM104C.EMD'}


def game_costumes():
    """The outfits from the Director's Cut and Deadly Silence, when given."""
    if 'dc' in GAMES:
        sys.path.insert(0, TOOLS)
        from jp_file_pictures import Disc
        disc = Disc(track1(GAMES['dc']))
        files = disc.files()
        out = os.path.join(USA, 'Costume', 'DC')
        os.makedirs(out, exist_ok=True)
        for name, theirs in DC_COSTUME.items():
            if theirs not in files:
                raise Fail("The Director's Cut disc has no " + theirs)
            open(os.path.join(out, name), 'wb').write(disc.read(*files[theirs]))
            print('  made Costume/DC/' + name, flush=True)
    if 'ds' in GAMES:
        tool('ds/costume.py', GAMES['ds'], GOG, os.path.join(USA, 'Costume'),
             '--weapons', os.path.join(USA, 'Players'))


def file_pictures():
    disc = GAMES.get('bio') or GAMES.get('sat')
    tool('jp_file_pictures.py', track1(disc), os.path.join(USA, 'Item_m2'))


def saturn_ticks():
    """The Saturn's Ticks (its two cave enemy models, PC format) and their three
    cries, from the Saturn disc."""
    disc = track1(GAMES['sat'])
    os.makedirs(os.path.join(USA, 'Enemy'), exist_ok=True)
    for name in ('EM1016.EMD', 'EM1116.EMD'):
        tool('saturn/convert.py', disc, 'ENEMY/' + name, os.path.join(USA, 'Enemy', name))
    tool('saturn/sound.py', disc, 'tick', os.path.join(USA, 'Sound'))


def music(mode):
    """The owner's recordings of a mode's music (ours/music/MODE)."""
    folder = os.path.join(APP, 'ours', 'music', mode)
    os.makedirs(os.path.join(USA, 'Sound'), exist_ok=True)
    for name in os.listdir(folder):
        shutil.copyfile(os.path.join(folder, name), os.path.join(USA, 'Sound', name))


def battle_game():
    """The Saturn Battle Game's rooms, models and screens, the Tyrant room's
    music from the PC's own two-part recording, and the owner's recordings of
    the Saturn's battle music."""
    tool('saturn/battle.py', track1(GAMES['sat']), GOG, USA)
    for name in os.listdir(os.path.join(APP, 'ours', 'battle')):    # its title screen, the owner's art
        shutil.copyfile(os.path.join(APP, 'ours', 'battle', name), os.path.join(USA, 'BATTLE', name))
    os.makedirs(os.path.join(USA, 'Sound'), exist_ok=True)
    tool('saturn/battle_music.py', '--tyrant', gog_file('Sound'), os.path.join(USA, 'Sound'))
    music('bat')


RE3_FILES = os.path.join(WORK, 're3files')


def re3_files():
    if not os.path.isdir(RE3_FILES):
        tool('model/classic.py', 'pull', track1(GAMES['re3']), RE3_FILES)


def grab_moves():
    """RE3's grab escapes and injured walk, fitted to RE1's characters."""
    re3_files()
    tool('make_grab_moves.py', GOG, RE3_FILES, USA)
    os.makedirs(os.path.join(USA, 'Players'), exist_ok=True)
    tool('make_injury_moves.py', GOG, os.path.join(RE3_FILES, 'BIO19', 'DATA', 'PLD'), os.path.join(USA, 'Players'))


# The VMU screen: RE3's own pictures (numbered as RE3 has them) beside the
# owner's title and portraits (ours/sources/vmu_art), as in the owner's
# "VMU Art" folder that make_vmu_screen.py reads.
RE3_VMU = {0: '00_access.png', 1: '01_connect.png', 2: '02_ok.png', 3: '03_error.png'}
RE3_VMU.update({9 + i: '%02d_%s_frame%d.png' % (9 + i, ('fine', 'caution', 'danger')[i // 4], i % 4 + 1) for i in range(12)})
RE3_VMU.update({21 + i: '%02d_poison_%s_frame%d.png' % (21 + i, ('fine', 'caution', 'danger')[i // 4], i % 4 + 1) for i in range(12)})


def vmu_pictures():
    """The memory card screen's VMU picture and the VMU screen's pictures,
    from RE3's own."""
    re3 = track1(GAMES['re3'])
    card = os.path.join(WORK, 'card')
    tool('make_card_assets.py', '--background', src('memcard_bg.png'), '--re3', re3,
         '--alphabet', src('menu_alphabet.png'), '--output', card)
    os.makedirs(DATA, exist_ok=True)
    shutil.copyfile(os.path.join(card, 'CARDVMU.TIM'), os.path.join(DATA, 'CARDVMU.TIM'))
    frames = os.path.join(WORK, 're3_vmu')
    tool('re3_vmu_frames.py', re3, frames)
    art = os.path.join(WORK, 'vmu_art')
    shutil.copytree(src('vmu_art'), art)
    for n, name in RE3_VMU.items():
        shutil.copyfile(os.path.join(frames, 'vmu_%02d.png' % n), os.path.join(art, name))
    tool('make_vmu_screen.py', art, os.path.join(DATA, 'VMUSCR.BIN'))


def zombie_voice():
    """The zombie technician's voice, RE2's female zombie (her model is put
    together with the costumes)."""
    tool('re2_zombie_voice.py', track1(GAMES['re2a']), os.path.join(USA, 'Sound'))


def extreme_battle():
    """Extreme Battle: its menu and PLAYER SELECT pictures (RE2's logo,
    lettering and select parts, the PC's Tyrant room, the Director's Cut
    item icons), Barry and Wesker as playable models, and their grunts from
    Deadly Silence, and the owner's recordings of its music."""
    pics = os.path.join(WORK, 'extreme')
    tool('extreme_pictures.py', track1(GAMES['re2a']), GOG, pics)
    tool('make_extreme_assets.py', '--background', src('extreme', 'menu_background.png'),
         '--logo', os.path.join(pics, 're2_logo.png'), '--letters', os.path.join(pics, 're2_letters.png'),
         '--top', src('extreme', 'select_top.png'), '--font', gog_file('Data', 'fontus.tim'),
         '--backdrop', os.path.join(pics, 'select_backdrop.png'),
         '--icons', os.path.join(DATA, 'ITEM_ALL.PIX'), '--icon-palette', gog_file('Data', 'STATUS.TIM'),
         '--output', DATA)
    tool('model/make_extreme_people.py', GOG, USA)
    # The grunts: the cartridge's sound archive, its three banks, then Barry01..04 / Wesker01..04.
    sys.path.insert(0, os.path.join(TOOLS, 'ds'))
    from cart import Cart
    grunts = os.path.join(WORK, 'grunts')
    os.makedirs(grunts, exist_ok=True)
    sdat = os.path.join(grunts, 'sound_data_evil.sdat')
    open(sdat, 'wb').write(Cart(GAMES['ds']).file('data/sound_data_evil.sdat'))
    tool('ds/sdat_bank.py', sdat, os.path.join(grunts, 'banks'), 'BANK_BARRY', 'BANK_WESKER', 'BANK_CHRIS')
    tool('ds/extreme_grunts.py', GOG, os.path.join(grunts, 'banks'), USA)
    music('ext')


def master_of_knifing():
    """Master of Knifing from the Deadly Silence cartridge, as "Get Master of
    Knifing files.bat" makes it - all but its menu screens
    (knife_screens.py), which are made from captures of the DS game."""
    rom, knife = GAMES['ds'], os.path.join(USA, 'KNIFE')
    tool('ds/knifing.py', rom, knife)
    tool('ds/knife_models.py', rom, GOG, knife)
    tool('ds/knife_sounds.py', rom, knife)
    tool('ds/knife_fx.py', rom, knife)
    tool('ds/knife_music.py', rom, os.path.join(USA, 'Sound'))


def rebirth():
    """Rebirth, as "Get Rebirth files.bat" makes it, in its order - all but
    the steps that start from captures of the DS game (the puzzle screens,
    the item bag and its icons)."""
    rom, dc = GAMES['ds'], track1(GAMES['dc'])
    tool('ds/rebirth_views.py', dc, rom, GOG, USA)
    tool('ds/rebirth_rooms.py', rom, USA)
    tool('ds/rebirth_effects.py', GOG, USA)
    tool('ds/rebirth_players.py', rom, GOG, USA)
    tool('ds/rebirth_cast.py', rom, GOG, USA)
    tool('ds/rebirth_enemies.py', rom, GOG, USA)
    tool('ds/rebirth_enemy_sounds.py', rom, USA)
    tool('ds/rebirth_scenes.py', rom, GOG, USA)
    tool('ds/rebirth_events.py', rom, GOG, USA)
    tool('ds/rebirth_voice_lengths.py', rom, GOG, USA)
    tool('ds/rebirth_message_times.py', rom, GOG, USA)
    tool('ds/rebirth_scene_people.py', USA, GOG)
    tool('ds/rebirth_items.py', GOG, USA)
    tool('ds/rebirth_steps.py', rom, USA)
    tool('ds/rebirth_puzzle_sounds.py', rom, USA)
    tool('ds/rebirth_puzzles.py', rom, GOG, USA)


def prototype_enemies():
    tool('make_prototype_enemies.py', track1(GAMES['proto']), GOG, USA)


STEPS = [
    ('Getting ready', setup, lambda: True),
    ('Putting together the costumes', own_models, lambda: True),
    ('Making the portraits and results pictures', pc_pictures, lambda: True),
    ('Making the Extras menu', extras_menu, lambda: True),
    ("Making the Director's Cut rooms", director_cut, lambda: MODES & {'arr', 'ext', 'reb'}),
    ("Making the extra outfits", game_costumes,
     lambda: 'cos' in MODES and ('dc' in GAMES or 'ds' in GAMES)),
    ('Copying the file pictures', file_pictures, lambda: 'pics' in MODES),
    ("Making the Saturn's Ticks", saturn_ticks, lambda: 'tick' in MODES),
    ('Making the Battle Game', battle_game, lambda: 'bat' in MODES),
    ('Making the grab escapes', grab_moves, lambda: 'grab' in MODES),
    ('Making the VMU pictures', vmu_pictures, lambda: 'vmu' in MODES),
    ("Making the zombie technician's voice", zombie_voice, lambda: 'voice' in MODES),
    ('Making Extreme Battle', extreme_battle, lambda: 'ext' in MODES),
    ('Making Master of Knifing', master_of_knifing, lambda: 'knife' in MODES),
    ('Making Rebirth', rebirth, lambda: 'reb' in MODES),
    ('Making the prototype enemies', prototype_enemies, lambda: 'proto' in MODES),
    ('Making the weapon pictures', weapon_sheets, lambda: True),
]


def main():
    todo = [(name, fn) for name, fn, when in STEPS if when()]
    try:
        if not GOG or not os.path.isdir(GOG):
            raise Fail('The PC game folder is missing.')
        for i, (name, fn) in enumerate(todo, 1):
            print('STEP %d %d %s' % (i, len(todo), name), flush=True)
            fn()
    except Fail as e:
        print('FAIL ' + str(e), flush=True)
        sys.exit(1)
    print('DONE', flush=True)


if __name__ == '__main__':
    main()
