#!/usr/bin/env python3
"""Package the Blender add-on (blender_re1/) with the converter it runs.

    make_blender_addon.py [OUT.zip]

Writes RE1_Blender_Addon.zip next to this script unless told otherwise.
Easier: double-click "Install Blender add-on.bat" in the re1-dreamcast
folder, which builds the zip and installs it into Blender for you (see
dreamcast/MODELS.md).
"""
import os
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
FILES = {"blender_re1/__init__.py": os.path.join("blender_re1", "__init__.py"),
         "blender_re1/emdtool.py": "emdtool.py",
         "blender_re1/rimage.py": "rimage.py",
         "blender_re1/classic.py": "classic.py"}


def build(out):
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        for arc, src in FILES.items():
            z.write(os.path.join(HERE, src), arc)
    return out


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'RE1_Blender_Addon.zip')
    print('wrote', build(out))


if __name__ == '__main__':
    main()
