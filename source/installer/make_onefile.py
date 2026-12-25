# Makes the one-file Disc Builder: installer/onefile/RE1 Disc Builder.exe
# A single program with everything inside it (the .NET runtime and the helper files), nothing to install.
# Run make_bundle.py first so installer/app holds the current game program and tools.
import os, subprocess, sys, zipfile
here = os.path.dirname(os.path.abspath(__file__))
app = os.path.join(here, 'app')
out = os.path.join(here, 'onefile')
os.makedirs(out, exist_ok=True)
payload = os.path.join(out, 'payload.zip')
with zipfile.ZipFile(payload, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    z.write(os.path.join(here, 'recipe.py'), 'recipe.py')
    for part in ('bin', 'game', 'ours', 'python', 'repo'):
        for root, dirs, files in os.walk(os.path.join(app, part)):
            dirs[:] = [d for d in dirs if d != '__pycache__']
            for f in files:
                full = os.path.join(root, f)
                z.write(full, os.path.relpath(full, app))
pub = os.path.join(out, 'publish')
r = subprocess.run(['dotnet', 'publish', '-c', 'Release', '-r', 'win-x64', '--self-contained', 'true',
                    '-p:OneFile=true', '-p:PublishSingleFile=true', '-p:IncludeNativeLibrariesForSelfExtract=true',
                    '-p:EnableCompressionInSingleFile=true', '-p:DebugType=none', '-o', pub],
                   cwd=os.path.join(here, 'DiscBuilder'))
if r.returncode: sys.exit(r.returncode)
final = os.path.join(out, 'RE1 Disc Builder.exe')
if os.path.exists(final): os.remove(final)
os.replace(os.path.join(pub, 'Disc Builder.exe'), final)
print('Made', final, round(os.path.getsize(final) / 1048576), 'MB')
