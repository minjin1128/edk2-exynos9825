# SPDX-License-Identifier: MIT
import hashlib
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from readback import compare
from verify import Ranges


class Readback(unittest.TestCase):
    def test_split_and_check(self):
        with TemporaryDirectory() as tmp:
            paths = []
            plan = dict(readback_plan=[], sha256={})
            for name, size, key in [("USERDATA", 32, "USERDATA.img"), ("SYSTEM", 10, "SYSTEM.img"),
                                    ("BOOT", 5, "BOOT.tar/boot.img")]:
                path = Path(tmp) / name
                paths.append(path)
                raw = bytes(range(size))
                path.write_bytes(raw)
                ranges = Ranges(name, 8)
                for i in range(0, len(raw), 3):
                    ranges.update(raw[i:i+3])
                plan["readback_plan"].extend(ranges.finish())
                plan["sha256"][key] = hashlib.sha256(raw).hexdigest()

            self.assertEqual(compare(plan, paths, [32, 10, 5], 8), 7)
            paths[2].write_bytes(b"wrong")
            with self.assertRaisesRegex(ValueError, "BOOT mismatch"):
                compare(plan, paths, [32, 10, 5], 8)
            plan["readback_plan"].reverse()
            with self.assertRaisesRegex(ValueError, "reordered"):
                compare(plan, paths, [32, 10, 5], 8)


if __name__ == "__main__":
    unittest.main()
