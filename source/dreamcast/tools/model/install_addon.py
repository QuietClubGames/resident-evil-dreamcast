"""Install the RE1 add-on into Blender - run BY Blender, not Python:

    blender -b --python install_addon.py

"Install Blender add-on.bat" (in the re1-dreamcast folder) does this: it
builds the add-on's zip from this folder, installs and turns it on, points
its overrides folder at this copy of re1-dreamcast, and saves Blender's
preferences. Close Blender first, or it writes its old preferences back.
"""
import os
import sys
import tempfile

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_blender_addon   # noqa: E402
sys.path.remove(HERE)       # else Blender finds blender_re1/ here, without the files the zip adds

REPO = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
GAME = r"F:\NonSteam\Resident Evil GOG\USA"


def main():
    out = make_blender_addon.build(os.path.join(tempfile.gettempdir(), "RE1_Blender_Addon.zip"))
    bpy.ops.preferences.addon_install(filepath=out, overwrite=True)
    bpy.ops.preferences.addon_enable(module="blender_re1")
    p = bpy.context.preferences.addons["blender_re1"].preferences
    p.overrides_folder = os.path.join(REPO, "dreamcast", "overrides", "USA")
    if not os.path.isdir(bpy.path.abspath(p.game_folder)) and os.path.isdir(GAME):
        p.game_folder = GAME
    bpy.ops.wm.save_userpref()
    print()
    print("RE1 add-on installed in Blender %s" % bpy.app.version_string)
    print("  game folder:      %s%s" % (p.game_folder, "" if os.path.isdir(bpy.path.abspath(p.game_folder))
                                         else "   <- NOT FOUND: set it in Edit > Preferences > Add-ons"))
    print("  overrides folder: %s" % p.overrides_folder)


main()
