# SPDX-License-Identifier: MIT
"""Check rejection of inconsistent published observations without a compiler."""

import unittest

from reproduce import check_asl, compare, read, ROOT, LIB


class Observations(unittest.TestCase):
    def setUp(self):
        self.gpu = read("g76j.json")["gpu"]
        self.rows = read("g76j.json")["table_wire"]["gicc"]
        self.os = read("windows.json")
        self.clock = read("clocks.json")

    def test_join_by_identity(self):
        self.os["hetero2"].reverse()
        self.clock["processors"].reverse()
        self.assertEqual(compare(self.rows, self.os, self.clock)["M4"], 1378000000)

    def test_duplicate_affinity(self):
        self.rows[4]["mpidr"] = self.rows[3]["mpidr"]
        with self.assertRaisesRegex(ValueError, "duplicate GICC affinity"):
            compare(self.rows, self.os, self.clock)

    def test_swapped_processor(self):
        self.os["hetero2"][3]["physical_if"] = 7
        with self.assertRaisesRegex(ValueError, "identity"):
            compare(self.rows, self.os, self.clock)

    def test_collapsed_class(self):
        self.os["hetero2"][3]["cpuset_scheduling"] = 1
        with self.assertRaisesRegex(ValueError, "prediction"):
            compare(self.rows, self.os, self.clock)

    def test_unlocked_pll(self):
        self.clock["domains"]["M4"]["con0"] = "0x809f0310"
        with self.assertRaisesRegex(ValueError, "PLL state"):
            compare(self.rows, self.os, self.clock)

    def test_prcb_disagreement(self):
        self.clock["processors"][5]["prcb_mhz"] += 1
        with self.assertRaisesRegex(ValueError, "PRCB MHz"):
            compare(self.rows, self.os, self.clock)

    def test_resource_order(self):
        src = ROOT / "firmware/g76j/N976nPlatformPkg" / LIB / "AcpiBspDsdt.asl"
        asl = src.read_text(encoding="utf-8")
        check_asl(asl, self.gpu)
        self.gpu["windows"][-2:] = self.gpu["windows"][-2:][::-1]
        with self.assertRaisesRegex(ValueError, "resource order"):
            check_asl(asl, self.gpu)


if __name__ == "__main__":
    unittest.main()
