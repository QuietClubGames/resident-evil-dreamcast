"""override_sources.py: for every file the disc adds (dreamcast/overrides/USA), which of the project's
tools names it - a first map of where each comes from, for the Disc Builder's recipe.
Prints one line per file group: the folder / file, and the tools that mention it."""
import os, re, collections
ROOT = r'C:/Users/user/Documents/Decomp RE1/re1-dreamcast'
OV = ROOT + '/dreamcast/overrides/USA'
tools = {}
for base in ('dreamcast/tools', 'tools'):
    for dp, dn, fn in os.walk(os.path.join(ROOT, base)):
        if '__pycache__' in dp: continue
        for f in fn:
            if f.endswith(('.py', '.bat', '.ps1', '.sh')):
                p = os.path.join(dp, f)
                try: tools[os.path.relpath(p, ROOT).replace('\\', '/')] = open(p, encoding='utf-8', errors='replace').read().lower()
                except OSError: pass
for f in os.listdir(ROOT):
    if f.endswith('.bat'): tools[f] = open(os.path.join(ROOT, f), encoding='utf-8', errors='replace').read().lower()
WHOLE = {'ARRANGE', 'REBIRTH', 'KNIFE', 'BATTLE'}
groups = collections.OrderedDict()
for dp, dn, fn in os.walk(OV):
    rel = os.path.relpath(dp, OV).replace('\\', '/')
    top = rel.split('/')[0]
    for f in fn:
        key = top if top in WHOLE else (rel + '/' if top == 'Costume' else rel + '/' + f)
        groups.setdefault(key, []).append(f)
for key, files in groups.items():
    needle = key.rstrip('/').split('/')[-1].lower()
    if key in WHOLE: needle = key.lower() + '/'
    stem = re.sub(r'\.\w+$', '', needle)
    hits = [t for t, src in tools.items() if needle in src or (len(stem) > 4 and stem in src)]
    print('%-34s %4d  %s' % (key, len(files), ', '.join(sorted(hits)[:5]) or '-'))
