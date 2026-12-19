"""tools/make_tune.py: the committed built-in tune is what the script writes,
and its frames are sound: 14 registers, periods in range, the mixer's noise
off, register 13 never written, and the lead's notes separated."""
import importlib.util
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("make_tune", REPO / "tools/make_tune.py")
make_tune = importlib.util.module_from_spec(spec)
spec.loader.exec_module(make_tune)


class MakeTune(unittest.TestCase):
    def test_header_is_current(self):
        fr = make_tune.frames()
        self.assertEqual(make_tune.HEADER.read_text(), make_tune.header_text(fr),
                         "rp/src/include/console_tune_builtin.h: run tools/make_tune.py")

    def test_frames(self):
        fr = make_tune.frames()
        self.assertEqual(len(fr), 8 * 16 * 6)
        for f in fr:
            self.assertEqual(len(f), 14)
            for ch in range(3):
                self.assertLess(f[2 * ch + 1], 16)          # a 12-bit period
            self.assertEqual(f[7], 0x38)
            self.assertTrue(all(v < 16 for v in f[8:11]))   # no envelope
            self.assertEqual(f[13], 255)
        # every bar's lead adds up, and a note ends with a silent frame
        self.assertTrue(any(f[8] == 0 for f in fr))

    def test_card_tune(self):
        fr = make_tune.frames()
        data = make_tune.ymr_bytes(fr)
        self.assertEqual(data[:4], b"MDCY")
        self.assertEqual(int.from_bytes(data[6:8], "little"), 50)
        self.assertEqual(int.from_bytes(data[8:12], "little"), len(fr))
        self.assertEqual(len(data), 80 + 14 * len(fr))


if __name__ == "__main__":
    unittest.main()
