"""make_bundle.py: put everything the Disc Builder runs beside it, so a fresh
computer needs nothing installed (step 3 of 7).

    python installer/make_bundle.py

Writes into installer/app:
    python/   a private Python 3.13 (this PC's C:/Python313, trimmed) + Pillow
    repo/     the project's conversion tools, in the project's own layout
    ours/     the owner's own work: pictures the tools read (sources/) and
              finished files (USA/) - see OURS_SOURCES and OURS_FINISHED
    bin/      cdi4dc.exe (ISO to CDI, GPL 3) and its source; moviestill.exe
    game/     the game program: 1ST_READ.BIN and IP.BIN from the last
              "Build disc.bat" - the players' program, without the developer
              tools (dreamcast/port/build/live/public)

Nothing from any Capcom game is copied here: the tools read the user's games
when the Disc Builder runs them.
"""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
APP = os.path.join(HERE, 'app')
PY = r'C:/Python313'
PIL_FROM = os.path.expandvars(r'%APPDATA%/Python/Python313/site-packages')

# Standard library parts the tools never use (tests, GUI, installers).
SKIP_LIB = {'test', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'site-packages',
            'lib2to3', 'pydoc_data', '__pycache__', 'venv', 'unittest', 'sqlite3'}
SKIP_DLL = ('_test', '_tkinter', 'tcl', 'tk86', '_sqlite3', 'sqlite3', '.ico', '.cat')

# What ships of the owner's own work (checked one by one on 3 Dec 2026: none of
# these holds anything from a Capcom game). Inputs the recipe's tools read:
OURS_SOURCES = ['extras/background.png', 'extras/office.png', 'extras/movies.txt', 'extras/credits.txt',
                'menu_alphabet.png', 'chris.png', 'jill.png', 'rebecca.png', 'barry.png', 'wesker.png',
                'results/chris_a.png', 'results/chris_c.png', 'results/chris_s.png',
                'results/jill_a.png', 'results/jill_c.png', 'results/jill_s.png',
                'memcard_bg.png',
                # Extreme Battle: the owner's menu picture and PLAYER SELECT top strip
                'extreme/menu_background.png', 'extreme/select_top.png']
# The owner's own VMU screen pictures (the title and the four portraits) from
# the "VMU Art" folder; the rest of that folder is RE3's, made at build time.
VMU_ART = os.path.join(os.path.dirname(ROOT), 'VMU Art')
OURS_VMU = ['04_title_RE1.png', 'NEW_portrait_chris.png', 'NEW_portrait_jill.png',
            'NEW_portrait_rebecca.png', 'NEW_portrait_barry.png']
# Finished files whose tools also want a Capcom picture we don't ship (the
# card screen's tool needs RE3's disc, the Extreme menu's RE2's logo), or that
# come only from the owner's art (menu font, Game Config/Options, pit view):
OURS_FINISHED = ['Data/MENUFONT.TIM', 'Data/CONFIGBG.PIX', 'Data/CONFFONT.TIM', 'Data/OPTIONBG.PIX',
                 'Data/BATTLEBG.PIX', 'Data/EXMENU.PIX', 'Data/EXSELPN.TIM', 'Data/CARDBG.PIX',
                 'Data/PITVIEW.TIM', 'Data/PITMASK.TIM',
                 # The owner's own save icons (owner, 3 Dec 2026).
                 'Data/SYSICON.BIN', 'Data/SAVECHR.BIN', 'Data/SAVECHRG.BIN', 'Data/SAVEJIL.BIN', 'Data/SAVEJILG.BIN',
                 # The owner's touched-up Type B portraits and B-rank endings,
                 # shipped as the owner's work (the owner's decision, 3 Dec 2026).
                 'Data/STATFACB.TIM', 'Data/STATFAWB.TIM', 'Data/RANKCB.PIX', 'Data/RANKJB.PIX',
                 # Alice's dress bending (the owner's own data).
                 'Costume/ALICE/DRESS.DAT']

# The owner's models that carry the game's own skeleton and moves inside them:
# only the owner's bytes ship, as a patch (dreamcast/tools/patchfile.py) that
# recipe.py applies to the player's own files ("gog:" the PC game's USA
# folder, "trial:" a file on the 1996 trial disc). The weapon fixes by other
# modders don't ship at all: the player adds their downloads (Mods).
# The owner's recordings of the Saturn's Battle Game music and RE2's Extreme
# Battle music (made with saturn/battle_music.py). No player's game holds them
# as sound files, so they ship (the owner's decision, 10 Dec 2026); recipe.py
# copies each set only with its mode.
OURS_MUSIC = {'bat': ['sat_battle.wav', 'sat_success.wav', 'sat_name.wav'],
              'ext': ['ex_battle.wav', 'ex_menu.wav']}

OURS_BATTLE = ['BTLOGO.BIN', 'BTTITLE0.PIX', 'BTTITLE1.PIX', 'BTTITLE2.PIX']

OURS_PATCHED = {
    # The owner's purple Hunter (shown in the model viewer when present) and
    # zombie technician (only with the female zombie mode).
    'Enemy/purple/em1006.emd': ['gog:Enemy/EM1006.EMD', 'gog:Enemy/EM1106.EMD'],
    'Enemy/EM1018.EMD': ['gog:Enemy/EM1000.EMD', 'gog:Enemy/EM1011.EMD'],
    'Costume/ALICE/CHAR11.EMD': ['gog:Enemy/CHAR11.EMD'],
    'Costume/NURSE/CHAR13.EMD': ['gog:Enemy/CHAR13.EMD'],
    'Costume/NURSE/EM1023.EMD': ['gog:Enemy/EM1023.EMD', 'gog:Enemy/EM1021.EMD'],
    'Costume/NURSE/EM102C.EMD': ['gog:Enemy/EM102C.EMD', 'gog:Enemy/EM1023.EMD'],
    'Costume/ZERO/CHAR13.EMD': ['gog:Enemy/CHAR13.EMD'],
    'Costume/ZERO/EM1023.EMD': ['gog:Enemy/EM1023.EMD', 'gog:Enemy/EM1021.EMD'],
    'Costume/ZERO/EM102C.EMD': ['gog:Enemy/EM102C.EMD', 'gog:Enemy/EM1023.EMD'],
    'Costume/AGENT/EM1022.EMD': ['gog:Enemy/EM1022.EMD', 'gog:Enemy/EM102D.EMD'],
    'Costume/CREATURE/CREATURE.EMD': ['gog:Enemy/EM1000.EMD'],
    'Costume/COCKTAIL/CHAR11.EMD': ['gog:Enemy/CHAR11.EMD', 'trial:EM102E.EMD'],
    'Players/W13.EMW': ['gog:Players/W13.EMW'],          # this project's fix of Jill's shotgun
}
GOG = r'F:/NonSteam/Resident Evil GOG/USA'
TRIAL = os.path.join(os.path.dirname(ROOT), 'Biohazard - Trial Version', 'biohazard-trial.iso')


def ignore(skip):
    return lambda d, names: [n for n in names if n in skip or n == '__pycache__' or n.endswith('.pyc')]


def fresh(path):
    if os.path.isdir(path):
        shutil.rmtree(path)
    os.makedirs(path)


def python():
    out = os.path.join(APP, 'python')
    fresh(out)
    for f in ('python.exe', 'python3.dll', 'python313.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'):
        shutil.copy2(os.path.join(PY, f), out)
    os.makedirs(os.path.join(out, 'DLLs'))
    for f in os.listdir(os.path.join(PY, 'DLLs')):
        if not f.startswith(SKIP_DLL) and not f.endswith(SKIP_DLL):
            shutil.copy2(os.path.join(PY, 'DLLs', f), os.path.join(out, 'DLLs'))
    shutil.copytree(os.path.join(PY, 'Lib'), os.path.join(out, 'Lib'), ignore=ignore(SKIP_LIB))
    site = os.path.join(out, 'Lib', 'site-packages')
    os.makedirs(site)
    shutil.copytree(os.path.join(PIL_FROM, 'PIL'), os.path.join(site, 'PIL'), ignore=ignore(set()))
    # A ._pth file makes this Python ignore any other Python on the computer:
    # only these folders are searched, and no user site-packages.
    with open(os.path.join(out, 'python313._pth'), 'w', encoding='utf-8') as f:
        f.write('Lib\nLib\\site-packages\nDLLs\n')


def tools():
    # Laid out as in the project (repo/dreamcast/tools, repo/tools, ...), because
    # the tools find each other by relative paths ('..', '..', '..', 'tools').
    out = os.path.join(APP, 'repo')
    fresh(out)
    skip = ignore({'flycast', 'build'})
    shutil.copytree(os.path.join(ROOT, 'dreamcast', 'tools'), os.path.join(out, 'dreamcast', 'tools'), ignore=skip)
    shutil.copytree(os.path.join(ROOT, 'tools'), os.path.join(out, 'tools'), ignore=skip)
    os.makedirs(os.path.join(out, 'src', 'game'))
    # source files some tools read tables from (Rebirth's scene and partner tables)
    for name in ('SoundTables.cpp', 'RebirthScene.cpp', 'RebirthPlayer.cpp'):
        shutil.copy2(os.path.join(ROOT, 'src', 'game', name), os.path.join(out, 'src', 'game'))
    shutil.copy2(os.path.join(HERE, 'recipe.py'), APP)     # what Build runs (step 5)


def ours():
    src = os.path.join(ROOT, 'dreamcast', 'overrides')
    out = os.path.join(APP, 'ours')
    fresh(out)
    for rel in OURS_SOURCES:
        os.makedirs(os.path.dirname(os.path.join(out, 'sources', rel)), exist_ok=True)
        shutil.copy2(os.path.join(src, 'sources', rel), os.path.join(out, 'sources', rel))
    os.makedirs(os.path.join(out, 'sources', 'vmu_art'))
    for name in OURS_VMU:
        shutil.copy2(os.path.join(VMU_ART, name), os.path.join(out, 'sources', 'vmu_art', name))
    # The Battle Game's title screen, from the owner's art (make_battle_title.py);
    # recipe.py copies it only when the Battle Game is made.
    for name in OURS_BATTLE:
        os.makedirs(os.path.join(out, 'battle'), exist_ok=True)
        shutil.copy2(os.path.join(src, 'USA', 'BATTLE', name), os.path.join(out, 'battle', name))
    for mode, names in OURS_MUSIC.items():
        os.makedirs(os.path.join(out, 'music', mode), exist_ok=True)
        for name in names:
            shutil.copy2(os.path.join(src, 'USA', 'Sound', name), os.path.join(out, 'music', mode, name))
    for rel in OURS_FINISHED:
        os.makedirs(os.path.dirname(os.path.join(out, 'USA', rel)), exist_ok=True)
        shutil.copy2(os.path.join(src, 'USA', rel), os.path.join(out, 'USA', rel))
    # The owner's models, as patches over the player's files.
    import json
    sys.path.insert(0, os.path.join(ROOT, 'dreamcast', 'tools'))
    import patchfile
    from jp_file_pictures import Disc
    trial = None
    manifest = {}
    for rel, bases in OURS_PATCHED.items():
        data = []
        for b in bases:
            kind, name = b.split(':', 1)
            if kind == 'gog':
                path = os.path.join(GOG, *name.split('/'))
                folder, want = os.path.split(path)
                hit = [f for f in os.listdir(folder) if f.lower() == want.lower()]
                data.append(open(os.path.join(folder, hit[0]), 'rb').read())
            else:
                trial = trial or Disc(TRIAL)
                data.append(trial.read(*trial.files()[name]))
        patch, own = patchfile.make(open(os.path.join(src, 'USA', rel), 'rb').read(), data)
        assert patchfile.apply(patch, data) == open(os.path.join(src, 'USA', rel), 'rb').read()
        target = os.path.join(out, 'patches', rel + '.pat')
        os.makedirs(os.path.dirname(target), exist_ok=True)
        open(target, 'wb').write(patch)
        manifest[rel] = bases
    json.dump(manifest, open(os.path.join(out, 'patches', 'patches.json'), 'w', encoding='utf-8'), indent=1)
    # The character select photos: the 40x48 photo on each card is the
    # owner's; the rest of the card is the PC game's, so only the photo ships.
    from PIL import Image
    os.makedirs(os.path.join(out, 'sources', 'select'))
    for who in ('chris', 'jill'):
        card = Image.open(os.path.join(src, 'sources', 'select', who + '_card.png')).convert('RGBA')
        card.crop((85, 72, 125, 120)).save(os.path.join(out, 'sources', 'select', who + '_photo.png'))


def bin():
    out = os.path.join(APP, 'bin')
    fresh(out)
    src = os.path.join(HERE, 'thirdparty', 'img4dc')
    shutil.copy2(os.path.join(src, 'cdi4dc.exe'), out)
    shutil.copy2(os.path.join(HERE, 'moviestill', 'moviestill.exe'), out)
    shutil.copytree(src, os.path.join(out, 'img4dc-source'), ignore=lambda d, n: [x for x in n if x.endswith('.exe')])


def game():
    out = os.path.join(APP, 'game')
    fresh(out)
    live = os.path.join(ROOT, 'dreamcast', 'port', 'build', 'live')
    public = os.path.join(live, 'public')
    # The players' program has no developer tools (the power-on shortcut and
    # the debug menu): build_live.sh makes it beside the test disc's program.
    # It says which it is in its start-up text, and must be from the same build.
    program = os.path.join(public, 'RESIDENT EVIL 1.bin')
    if not os.path.exists(program):
        sys.exit('No players\' program yet: run "Build disc.bat" first.')
    text = open(program, 'rb').read()
    if b'player program, developer tools left out' not in text or b'developer tools included' in text:
        sys.exit('NOT SAFE TO HAND OUT - the program in build/live/public has the developer tools in it.')
    if os.path.getmtime(os.path.join(public, '1ST_READ.BIN')) < os.path.getmtime(os.path.join(live, '1ST_READ.BIN')):
        sys.exit('The players\' program is older than the test disc\'s: run "Build disc.bat" again.')
    for f in ('1ST_READ.BIN', 'IP.BIN'):
        shutil.copy2(os.path.join(public, f), out)


def private():
    """Nothing handed out may name this computer, its user or its folders.

    The project's tools carry a few of this PC's paths as defaults (the Linux
    home folder, the Windows user folder); in the copies that ship they become
    "user". Then every file is checked, and the bundle stops if one still
    holds this PC's user name or computer name.
    """
    import re
    swaps = [(re.compile(rb'/home/[A-Za-z0-9_.-]+/'), rb'/home/user/'),
             (re.compile(rb'([A-Za-z]:[\\/]+Users[\\/]+)[^\\/\r\n"\']+', re.I), rb'\1user'),
             (re.compile(rb'(/mnt/[a-z]/Users/)[^/\r\n"\']+', re.I), rb'\1user')]
    for part in ('repo', 'bin'):
        for folder, _, files in os.walk(os.path.join(APP, part)):
            for f in files:
                path = os.path.join(folder, f)
                data = open(path, 'rb').read()
                if b'\0' in data:
                    continue                    # not a text file
                clean = data
                for find, put in swaps:
                    clean = find.sub(put, clean)
                if clean != data:
                    open(path, 'wb').write(clean)
    stale = os.path.join(APP, 'Disc Builder.pdb')   # from builds before DebugType none
    if os.path.exists(stale):
        os.remove(stale)
    names = [n for n in (os.environ.get('USERNAME', ''), os.environ.get('COMPUTERNAME', '')) if len(n) > 2]
    bad = []
    for folder, _, files in os.walk(APP):
        for f in files:
            path = os.path.join(folder, f)
            low = open(path, 'rb').read().lower()
            for n in names:
                if n.lower().encode() in low or n.lower().encode('utf-16le') in low:
                    bad.append('%s names "%s"' % (os.path.relpath(path, APP), n))
    if bad:
        sys.exit('NOT SAFE TO HAND OUT - these files name this computer:\n  ' + '\n  '.join(bad))
    print('privacy check: no file names this computer')


def size(path):
    return sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(path) for f in fs)


if __name__ == '__main__':
    parts = sys.argv[1:] or ['python', 'tools', 'ours', 'bin', 'game']
    for p in parts:
        globals()[p]()
        print('%-7s %6.1f MB' % (p, size(os.path.join(APP, 'repo' if p == 'tools' else p)) / 1e6))
    private()
