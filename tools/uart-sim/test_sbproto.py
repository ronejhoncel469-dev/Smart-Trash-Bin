import unittest

import sbproto as p


class Golden(unittest.TestCase):
    # Same strings as test_golden_frames_match_python_tool in the C++ tests.
    def test_golden(self):
        self.assertEqual(p.build("DET", 7, "plastic", "0.91", 1, 0, 412), "$DET,7,plastic,0.91,1,0,412*32\n")
        self.assertEqual(p.build("ACK", 0, 42, "EVT"), "$ACK,0,42,EVT*14\n")
        self.assertEqual(p.build("EVT", 12, 1765000000, "04A1B2C3", "none", "0.00", 0, 1, "metal", 3),
                         "$EVT,12,1765000000,04A1B2C3,none,0.00,0,1,metal,3*4E\n")


class Parsing(unittest.TestCase):
    def test_round_trip(self):
        f = p.parse(p.build("CARD", 3, "04A1B2C3", "2021-00101", "Juan, Dela Cruz", "student", 3, 4))
        self.assertEqual(f.type, "CARD")
        self.assertEqual(f.seq, 3)
        self.assertEqual(f.fields[2], "Juan  Dela Cruz")  # reserved comma sanitised

    def test_errors(self):
        good = p.build("CAP", 5)
        with self.assertRaises(p.ParseError):
            p.parse(good.replace("CAP", "CAQ"))  # checksum no longer matches
        for bad in ("CAP,5*00", "$CAP,5", "$CAP,5*4", "$CAP,5*ZZ", "$NOPE,1*" + "%02X" % p.checksum("NOPE,1")):
            with self.assertRaises(p.ParseError):
                p.parse(bad)

    def test_reader_split_and_joined(self):
        r = p.Reader()
        a, b = p.build("ITEM", 1), p.build("DET", 2, "paper", "0.80", 1, 0, 300)
        frames = r.feed(a[:5]) + r.feed(a[5:] + b)
        self.assertEqual([f.type for f in frames], ["ITEM", "DET"])
        frames = r.feed("$DET,9,pla" + p.build("PONG", 4))
        self.assertEqual([f.type for f in frames], ["PONG"])
        self.assertEqual(r.stats["truncated"], 1)

    def test_too_long(self):
        with self.assertRaises(ValueError):
            p.build("ERR", 1, "x" * 250)


class Fusion(unittest.TestCase):
    def test_table(self):
        self.assertEqual(p.fuse("metal", 0.65, 1, True), ("metal", False))
        self.assertEqual(p.fuse("none", 0.0, 0, True), ("metal", False))
        self.assertEqual(p.fuse("metal", 0.95, 1, False), ("unknown", False))
        self.assertEqual(p.fuse("plastic", 0.75, 1, False), ("plastic", False))
        self.assertEqual(p.fuse("paper", 0.69, 1, False), ("unknown", False))
        self.assertEqual(p.fuse("unknown", 0.99, 1, False), ("unknown", False))
        self.assertEqual(p.fuse("plastic", 0.9, 2, True), ("unknown", True))


if __name__ == "__main__":
    unittest.main()
