"""Blender check for emdtool.py (run by Blender, not Python):

    blender -b --python blender_roundtrip.py -- IN.glb OUT.glb [STILL.png ACTION FRAME]

Imports IN.glb as a user would (File > Import > glTF 2.0, the defaults),
exports it again as OUT.glb (File > Export > glTF 2.0: the defaults, with
every action), and optionally renders the armature posed by ACTION at FRAME
to STILL.png, to see that the animation looks right.
"""
import sys

import bpy

args = sys.argv[sys.argv.index('--') + 1:]
src, dst = args[0], args[1]
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
# The game's 30 frames a second, set BEFORE importing (as the guide says):
# at Blender's default 24 the importer moves keys onto its own frames.
scene.render.fps = 30
bpy.ops.import_scene.gltf(filepath=src)
print('objects:', [(o.name, o.type) for o in scene.objects])
print('actions:', len(bpy.data.actions))

if len(args) >= 5:
    still, action, frame = args[2], args[3], int(args[4])
    arm = next(o for o in scene.objects if o.type == 'ARMATURE')
    act = next(a for a in bpy.data.actions if a.name.split('|')[-1].startswith(action))
    arm.animation_data_create()
    arm.animation_data.action = act
    scene.frame_set(frame)
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    scene.collection.objects.link(cam)
    cam.location = (0.0, -5.5, 0.9)
    cam.rotation_euler = (1.5708, 0, 0)
    scene.camera = cam
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.rotation_euler = (0.8, 0.2, 0.3)
    scene.collection.objects.link(sun)
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.color_type = 'TEXTURE'
    scene.render.resolution_x, scene.render.resolution_y = 480, 480
    scene.render.filepath = still
    bpy.ops.render.render(write_still=True)
    arm.animation_data.action = None
    scene.frame_set(0)

bpy.ops.export_scene.gltf(filepath=dst, export_format='GLB', export_animation_mode='ACTIONS')
print('exported', dst)
