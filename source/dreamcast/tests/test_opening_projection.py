"""The Dreamcast model path must match the PC's Y-axis/camera composition."""

import importlib.util
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    'compare_opening_projection', ROOT / 'tools' / 'compare_opening_projection.py')
PROJECTION = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROJECTION)


class OpeningProjectionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (ROOT / 'disc' / 'opening_chris.rply').is_file():
            raise unittest.SkipTest('requires locally prepared, licensed game assets')

    def test_tilted_chris_cut_matches_pc_transform(self):
        _median, old_max, corrected_max = PROJECTION.compare(
            ROOT / 'disc', 0, 500, verbose=False)
        self.assertGreater(old_max, 40)
        self.assertLess(corrected_max, 0.01)

    def test_jill_cut_matches_pc_transform(self):
        _median, _old_max, corrected_max = PROJECTION.compare(
            ROOT / 'disc', 1, 600, verbose=False)
        self.assertLess(corrected_max, 0.01)

    def test_companion_joints_use_same_transform(self):
        for character, frame, actor in ((0, 500, 1), (0, 100, 2),
                                        (1, 600, 1), (1, 600, 2)):
            with self.subTest(character=character, actor=actor):
                _median, _old_max, corrected_max = PROJECTION.compare(
                    ROOT / 'disc', character, frame, actor=actor, verbose=False)
                self.assertLess(corrected_max, 0.01)
