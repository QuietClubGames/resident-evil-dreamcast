"""Checks that first-room data is parsed rather than inferred from filenames."""

import importlib.util
import struct
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "inspect_scene", ROOT / "tools" / "inspect_scene.py")
SCENE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(SCENE)
ANIM_SPEC = importlib.util.spec_from_file_location(
    "prepare_scene_preview", ROOT / "tools" / "prepare_scene_preview.py")
ANIM = importlib.util.module_from_spec(ANIM_SPEC)
# prepare_scene_preview imports inspect_scene from the same tools directory.
import sys
sys.path.insert(0, str(ROOT / "tools"))
ANIM_SPEC.loader.exec_module(ANIM)
import compare_room_masks as MASK_COMPARE
OVERLAY_SPEC = importlib.util.spec_from_file_location(
    "prepare_room_overlays", ROOT / "tools" / "prepare_room_overlays.py")
OVERLAYS = importlib.util.module_from_spec(OVERLAY_SPEC)
OVERLAY_SPEC.loader.exec_module(OVERLAYS)
EVENT_SPEC = importlib.util.spec_from_file_location(
    "inspect_opening_events", ROOT / "tools" / "inspect_opening_events.py")
EVENTS = importlib.util.module_from_spec(EVENT_SPEC)
EVENT_SPEC.loader.exec_module(EVENTS)


class SceneAssetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (ROOT / "disc" / "room1060.rdt").is_file():
            raise unittest.SkipTest("requires locally prepared, licensed game assets")

    def test_original_room_has_eight_cameras(self):
        room = SCENE.inspect_room(ROOT / "disc" / "room1060.rdt")
        self.assertEqual(len(room["cameras"]), 8)
        self.assertEqual(room["cameras"][0]["from"], (17100, -18000, 20700))
        self.assertEqual(room["cameras"][6]["fov"], 230)
        for camera_id in range(8):
            with self.subTest(camera=camera_id):
                image = ROOT / "disc" / f"rc106{camera_id}.pix"
                self.assertEqual(image.stat().st_size, 320 * 240 * 2)

    def test_selected_players_have_valid_real_meshes(self):
        for name in ("char10", "char11"):
            with self.subTest(name=name):
                model = SCENE.inspect_emd(ROOT / "disc" / f"{name}.emd")
                self.assertEqual(model["objects"], 16)
                self.assertGreater(model["triangles"], 600)
                self.assertEqual(model["tim_flags"], 9)

    def test_chris_opening_jill_uses_separate_pc_weapon(self):
        room = (ROOT / "disc" / "room1060.rdt").read_bytes()
        # The second enemy_set is Jill (0x21), with behavior_flags=2.
        self.assertEqual(room[0x2fd34 + 1:0x2fd34 + 3], b"\x21\x02")
        weapon = (ROOT / "disc" / "ws212.tmd").read_bytes()
        self.assertEqual(struct.unpack_from("<3I", weapon), (0x41, 0, 1))
        self.assertEqual(struct.unpack_from("<I", weapon, 12 + 20)[0], 46)
        # The PC texture pass assigns the weapon Jill's existing texture bank.
        self.assertEqual((ROOT / "disc" / "em1021.argb1555").read_bytes(),
                         (ROOT / "disc" / "char11.argb1555").read_bytes())

    def test_npc_turn_animation_uses_distinct_original_poses(self):
        wesker = (ROOT / "disc" / "em1024.emd").read_bytes()
        first, delay = ANIM.animation_frame(wesker, 7, 0)
        second, _ = ANIM.animation_frame(wesker, 7, 1)
        self.assertEqual(delay, 1)
        self.assertNotEqual(first, second)

    def test_chris_intro_animation_comes_from_room_not_character_emd(self):
        room = (ROOT / "disc" / "room1060.rdt").read_bytes()
        sections = (struct.unpack_from("<I", room, 0x6c)[0],
                    struct.unpack_from("<I", room, 0x70)[0])
        first, _ = ANIM.animation_frame(room, 39, 0,
                                        section_offsets=sections)
        later, _ = ANIM.animation_frame(room, 39, 10,
                                        section_offsets=sections)
        self.assertNotEqual(first, later)
        count = struct.unpack_from("<H", room, sections[1] + 39 * 4)[0]
        self.assertEqual(count, 14)

    def test_model_texture_atlas_matches_tim_halves_and_pc_uvs(self):
        for name in ("char10", "char11", "em1021", "em1022", "em1024"):
            with self.subTest(name=name):
                source = (ROOT / "disc" / f"{name}.emd").read_bytes()
                atlas = ANIM.texture_pages(ROOT / "disc" / f"{name}.emd")
                self.assertEqual(len(atlas), 256 * 256 * 2)
                tex = struct.unpack_from("<I", source, len(source) - 4)[0]
                clut_size = struct.unpack_from("<I", source, tex + 8)[0]
                image = tex + 8 + clut_size
                for x in (0, 127, 128, 255):
                    index = source[image + 12 + x]
                    palette = struct.unpack_from(
                        "<H", source, tex + 20 + (x // 128) * 512 + index * 2)[0]
                    actual = struct.unpack_from("<H", atlas, x * 2)[0]
                    self.assertEqual(actual, ANIM.argb1555(palette, index))
                mesh = struct.unpack_from("<I", source, len(source) - 8)[0]
                base = mesh + 12
                objects = struct.unpack_from("<I", source, mesh + 8)[0]
                for obj in range(objects):
                    tri_offset, tri_count = struct.unpack_from(
                        "<2I", source, base + obj * 28 + 16)
                    for tri in range(tri_count):
                        record = base + tri_offset + tri * 28
                        page = struct.unpack_from("<H", source, record + 10)[0] & 1
                        for corner in range(3):
                            u = source[record + 4 + corner * 4]
                            self.assertLess(u, 128)
                            self.assertEqual((page * 128 + u) // 128, page)

    def test_opening_models_have_pc_gouraud_normals(self):
        for name in ('char10', 'char11', 'em1024', 'em1021', 'em1022'):
            with self.subTest(model=name):
                data = (ROOT / 'disc' / f'{name}.emd').read_bytes()
                mesh = struct.unpack_from('<I', data, len(data) - 8)[0]
                base = mesh + 12
                checked = 0
                for bone in range(15):
                    vertex_offset, vertex_count, normal_offset, normal_count, \
                        triangle_offset, triangle_count, _ = struct.unpack_from(
                            '<7I', data, base + bone * 28)
                    self.assertGreater(normal_count, 0)
                    self.assertLessEqual(base + normal_offset + normal_count * 8,
                                         len(data))
                    for triangle in range(triangle_count):
                        packet = base + triangle_offset + triangle * 28
                        for corner in range(3):
                            normal, vertex = struct.unpack_from(
                                '<2H', data, packet + 16 + corner * 4)
                            self.assertLess(normal, normal_count)
                            self.assertLess(vertex, vertex_count)
                            checked += 1
                self.assertGreater(checked, 1000)

    def test_opening_events_have_scenario_specific_initial_timing(self):
        chris = EVENTS.trace_prefix(ROOT / "disc" / "room1060.rdt", 0)
        jill = EVENTS.trace_prefix(ROOT / "disc" / "room1061.rdt", 0)
        self.assertTrue(any("create event slot 1 script 1" in step["action"]
                            for step in chris))
        self.assertTrue(any("set player behavior 2" in step["action"] and
                            step["frame"] == 10 for step in jill))
        self.assertTrue(any("set enemy slot 1 behavior 2" in step["action"]
                            for step in jill))
        self.assertTrue(any(step["action"] == "execute SCD 09 06" and
                            step["frame"] >= 165 for step in jill))
        self.assertTrue(any(step["action"] == "execute SCD 09 05" and
                            step["frame"] >= 972 for step in jill))
        self.assertEqual(jill[-1]["action"], "end event")
        self.assertEqual(chris[-1]["action"], "end event")
        self.assertGreaterEqual(chris[-1]["frame"], 702)
        self.assertGreaterEqual(jill[-1]["frame"], 972)
        for voice_id in (*range(6), *range(0x19, 0x1e)):
            self.assertGreater((ROOT / "disc" / f"voice_{voice_id:02x}.pcm")
                               .stat().st_size, 1000)

    def test_fresh_new_game_cast_and_positions(self):
        chris = ANIM.initial_cast(ROOT / "disc" / "room1060.rdt", 0)
        jill = ANIM.initial_cast(ROOT / "disc" / "room1061.rdt", 1)
        self.assertEqual([actor[0] for actor in chris],
                         ["char10", "em1024", "em1021"])
        self.assertEqual([actor[0] for actor in jill],
                         ["char11", "em1024", "em1022"])
        self.assertEqual(chris[0][1], [14600.0, 0.0, 5000.0])
        self.assertEqual(jill[0][1], [18500.0, 0.0, 2500.0])

    def test_baked_preview_matches_event_targets_and_memory_size(self):
        for scenario, expected_count in ((0, 2033), (1, 2037)):
            with self.subTest(scenario=scenario):
                data = (ROOT / "disc" / f"scene106{scenario}.tri").read_bytes()
                import struct
                self.assertEqual(data[:4], b'RE3A')
                frames, triangles = struct.unpack_from('<II', data, 4)
                self.assertEqual((frames, triangles), (48, expected_count))
                self.assertEqual(len(data), 12 + frames * triangles * 64)
                self.assertEqual(sum(data[12 + i * 64] == 3
                                     for i in range(triangles)), 6)
                cameras = (ROOT / 'disc' / f'scene106{scenario}.cam').read_bytes()
                self.assertEqual(len(cameras), frames)
                if scenario == 0:
                    self.assertEqual(set(cameras), {0})
                else:
                    self.assertEqual(cameras[:20], bytes(20))
                    self.assertEqual(cameras[20:], bytes([1]) * (frames - 20))
                model_depths = []
                for i in range(triangles):
                    offset = 12 + i * 64
                    if data[offset] == 3:
                        continue
                    for corner in range(3):
                        _, _, depth, u, v = struct.unpack_from(
                            '<5f', data, offset + 4 + corner * 20)
                        self.assertGreater(depth, 1000)
                        self.assertLess(depth, 100000)
                        self.assertGreaterEqual(u, 0)
                        self.assertLessEqual(u, 1)
                        self.assertGreaterEqual(v, 0)
                        self.assertLessEqual(v, 1)
                        model_depths.append(depth)
                # The PVR depth pass must receive actual eye-space depths,
                # not one flat value for every triangle.
                self.assertGreater(max(model_depths) - min(model_depths), 1000)

    def test_original_shadow_mask_is_baked(self):
        data = ANIM.shadow_texture(ROOT / "disc" / "kage.tim")
        self.assertEqual(len(data), 32 * 32 * 2)
        self.assertTrue(any(data))
        self.assertEqual(data, (ROOT / "disc" / "shadow.argb4444").read_bytes())

    def test_room_foreground_sprites_keep_source_depths(self):
        room = (ROOT / 'disc' / 'room1060.rdt').read_bytes()
        for camera, count in ((0, 48), (1, 47), (2, 36), (3, 29),
                              (4, 26), (5, 64), (6, 51)):
            with self.subTest(camera=camera):
                sprites = OVERLAYS.sprites_for_camera(room, camera)
                self.assertEqual(len(sprites), count)
                self.assertTrue(all(0 <= sprite[6] <= 4095
                                    for sprite in sprites))
                data = (ROOT / 'disc' / f'osp106{camera}.ovl').read_bytes()
                self.assertEqual(data[:4], b'ROVL')
                self.assertEqual(struct.unpack_from('<I', data, 4)[0], count)
                self.assertEqual(len(data), 8 + count * 16)
                self.assertEqual((ROOT / 'disc' /
                                  f'osp106{camera}.argb1555').stat().st_size,
                                 256 * 256 * 2)

    def test_all_cameras_use_matching_embedded_tim_pixels(self):
        room = (ROOT / 'disc' / 'room1060.rdt').read_bytes()
        for camera, dimensions in ((0, (128, 120)), (1, (128, 192)),
                                   (2, (128, 176)), (3, (128, 104)),
                                   (4, (128, 96)), (5, (256, 256)),
                                   (6, (128, 256))):
            with self.subTest(camera=camera):
                tim = OVERLAYS.embedded_camera_tim(room, camera)
                pixels, width, height = OVERLAYS.texture_from_tim(tim)
                self.assertEqual((width, height), dimensions)
                self.assertEqual(pixels, (ROOT / 'disc' /
                                          f'osp106{camera}.argb1555').read_bytes())
                self.assertTrue(all(u + w <= width and v + h <= height
                                    for _x, _y, w, h, u, v, _depth, _flags in
                                    OVERLAYS.sprites_for_camera(room, camera)))
                count, _exact, mean_diff = MASK_COMPARE.compare(
                    pixels,
                    (ROOT / 'disc' / f'rc106{camera}.pix').read_bytes(),
                    OVERLAYS.sprites_for_camera(room, camera))
                self.assertGreater(count, 1000)
                self.assertLess(mean_diff, 3.0)

    def test_room_mask_uvs_match_pc_page_conversion(self):
        room = (ROOT / 'disc' / 'room1060.rdt').read_bytes()
        # RoomInit sets bank 6. AddSprite's page origin is bank*64, so the
        # page terms cancel; all ROOM106 mask U values are 8-bit aligned.
        for camera in range(7):
            for _x, _y, width, height, u, v, _depth, flags in \
                    OVERLAYS.sprites_for_camera(room, camera):
                trans_mode = (flags & 0x180) >> 7
                factor = (1, 2, 4, 8)[trans_mode]
                pc_u = factor * (6 * 64 + u // factor - 6 * 64)
                self.assertEqual(pc_u, u)
                self.assertLessEqual(v + height, 256)


if __name__ == "__main__":
    unittest.main()
