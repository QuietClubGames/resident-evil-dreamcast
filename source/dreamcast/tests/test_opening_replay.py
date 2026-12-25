"""The Dreamcast replay must reject missing, shifted, or partial PC frames."""

import csv
import importlib.util
import struct
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    'pack_opening_replay', ROOT / 'tools' / 'pack_opening_replay.py')
REPLAY = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(REPLAY)


class OpeningReplayTests(unittest.TestCase):
    def make_capture(self, folder: Path, mismatch=False, end=True):
        trace = folder / 'trace.csv'
        poses = folder / 'poses.bin'
        fields = ['update', 'engine_frame', 'character', 'camera', 'voice_cue',
                  'voice']
        fields += [f'{actor}_{field}' for actor in ('player', 'npc0', 'npc1')
                   for field in ('x', 'y', 'z', 'yaw')]
        with trace.open('w', newline='', encoding='utf-8') as stream:
            writer = csv.DictWriter(stream, fieldnames=fields)
            writer.writeheader()
            for index in range(2):
                row = {field: 0 for field in fields}
                row.update(update=index, engine_frame=index + 1,
                           character=1, camera=index, voice_cue=25 if index else -1,
                           voice=index)
                writer.writerow(row)
            if end:
                stream.write('END\n')
        with poses.open('wb') as stream:
            stream.write(REPLAY.POSE_HEADER.pack(b'REPS', 1))
            for index in range(2):
                stream.write(REPLAY.POSE_FRAME.pack(
                    index + 1, index + (1 if mismatch else 0), 1, 2, 7))
                stream.write(bytes((1, 0)))
                for _ in range(3):
                    stream.write(bytes((15,)))
                    stream.write(bytes(15 * 32))
        return trace, poses

    def test_complete_frame_aligned_capture(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            trace, poses = self.make_capture(folder)
            target = folder / 'opening.rply'
            sfx = folder / 'sfx.csv'
            sfx.write_text('update,sound_id\n1,43\n', encoding='utf-8')
            self.assertEqual(REPLAY.pack(trace, poses, target, 1, sfx), 2)
            data = target.read_bytes()
            self.assertEqual(REPLAY.HEADER.unpack_from(data),
                             (b'RPLY', 4, 1, 2, REPLAY.FRAME_SIZE))
            self.assertEqual(len(data), REPLAY.HEADER.size + 2 * REPLAY.FRAME_SIZE)
            self.assertEqual(REPLAY.FRAME_PREFIX.unpack_from(data, 20),
                             (0, 7, -1, 2, 0, -1, -1, 1))
            self.assertEqual(REPLAY.FRAME_PREFIX.unpack_from(
                data, 20 + REPLAY.FRAME_SIZE),
                (1, 7, 25, 2, 1, 43, -1, 1))

    def test_sfx_capture_preserves_two_calls_in_one_update(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            trace, poses = self.make_capture(folder)
            sfx = folder / 'sfx.csv'
            sfx.write_text('update,sound_id\n1,42\n1,43\n', encoding='utf-8')
            target = folder / 'two.rply'
            REPLAY.pack(trace, poses, target, 1, sfx)
            self.assertEqual(REPLAY.FRAME_PREFIX.unpack_from(
                target.read_bytes(), 20 + REPLAY.FRAME_SIZE)[5:7],
                (42, 43))

    def test_mismatch_and_missing_handoff_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            trace, poses = self.make_capture(folder, mismatch=True)
            with self.assertRaisesRegex(ValueError, 'mismatch'):
                REPLAY.pack(trace, poses, folder / 'bad.rply', 1)
            trace, poses = self.make_capture(folder, end=False)
            with self.assertRaisesRegex(ValueError, 'handoff'):
                REPLAY.pack(trace, poses, folder / 'bad.rply', 1)


if __name__ == '__main__':
    unittest.main()
