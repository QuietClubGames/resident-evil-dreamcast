"""Small regression for the RE1 PC background PAK decoder."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from pak_view import PakDecoder


class PakDecoderTests(unittest.TestCase):
    def test_kwkwk_appends_first_byte_after_previous_string(self):
        # 9-bit MSB-first codes: 'A', 'B', dictionary 'AB', then the not-yet-
        # defined code 0x105, which must expand to 'ABA', then end-of-stream.
        compressed = bytes.fromhex("2090a0705800")
        self.assertEqual(PakDecoder(compressed).run(), b"ABABABA")


if __name__ == "__main__":
    unittest.main()
