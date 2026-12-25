"""The full-event trace packer must reject gaps and incomplete recordings."""

import csv
import importlib.util
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    'import_opening_trace', ROOT / 'tools' / 'import_opening_trace.py')
TRACE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(TRACE)


class OpeningTraceTests(unittest.TestCase):
    def rows(self, path, updates=(0, 1, 2), end=True):
        names = ['update', 'character', 'camera', 'voice', 'events']
        names += [f'{prefix}_{field}' for prefix in ('player', 'npc0', 'npc1')
                  for field in TRACE.ACTOR_FIELDS]
        with path.open('w', newline='', encoding='utf-8') as stream:
            writer = csv.DictWriter(stream, fieldnames=names)
            writer.writeheader()
            for index, update in enumerate(updates):
                row = {name: 0 for name in names}
                row.update(update=update, character=1, camera=index % 2,
                           events=0 if end and index == len(updates) - 1 else 1)
                writer.writerow(row)

    def test_complete_trace_packs_bounded_records(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'source.csv'
            target = Path(directory) / 'event.bin'
            self.rows(source)
            self.assertEqual(TRACE.pack_trace(source, target, 1), 2)
            data = target.read_bytes()
            self.assertEqual(len(data), TRACE.HEADER.size + 2 * TRACE.RECORD.size)
            self.assertEqual(TRACE.HEADER.unpack_from(data),
                             (b'REVT', 1, 1, 2))

    def test_gapped_or_unfinished_trace_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'source.csv'
            target = Path(directory) / 'event.bin'
            self.rows(source, (0, 2, 3))
            with self.assertRaisesRegex(ValueError, 'missing or duplicate'):
                TRACE.pack_trace(source, target, 1)
            self.rows(source, end=False)
            with self.assertRaisesRegex(ValueError, 'completed'):
                TRACE.pack_trace(source, target, 1)

    def test_room_transition_ends_opening_even_if_event_slot_reused(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'source.csv'
            target = Path(directory) / 'event.bin'
            self.rows(source, (0, 1), end=False)
            with source.open('a', encoding='utf-8') as stream:
                stream.write('END\n')
            self.assertEqual(TRACE.pack_trace(source, target, 1), 2)


if __name__ == '__main__':
    unittest.main()
