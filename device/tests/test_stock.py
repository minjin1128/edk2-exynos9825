#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Stock guide rehearsal using only synthetic 4Kn file pairs."""
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stock import plan
from test_layout import B, header, table
import test_layout


def change(data, index):
    return data[:index] + bytes([data[index] ^ 1]) + data[index+1:]


class Stock(unittest.TestCase):
    def setUp(self):
        fixture = test_layout.Layout()
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        self.stock = fixture.first.parent
        self.esp = table()
        self.basic = self.esp.copy()
        self.basic[3200:3216] = plan.gpt.BASIC
        fixture.pair(self.basic)
        self.before = plan.capture(self.stock)
        self.after = plan.convert(self.before)

    def command(self, *args):
        return subprocess.run([sys.executable, "-B", plan.__file__, "--original", self.stock, *args],
                              text=True, capture_output=True, timeout=10)

    def test_export_and_preservation(self):
        d = self.stock / "private"
        result = self.command("--out", d)
        self.assertEqual(result.returncode, 0, result.stderr)
        expected = (self.before[0][:B] + header(self.esp) + self.esp,
                    bytes(self.esp) + header(self.esp, backup=True))
        self.assertEqual(plan.capture(d / "esp"), expected)
        self.assertEqual(plan.capture(d / "original"), self.before)
        self.assertEqual(plan.capture(self.stock), self.before)
        records = (d / "SHA256SUMS").read_text().splitlines()
        self.assertEqual(len(records), 12)
        for row in records:
            digest, path = row.split("  ")
            self.assertEqual(sha256((d / path).read_bytes()).hexdigest(), digest)
        for name, pair in (("original", self.before), ("esp", expected)):
            for key in "BHPM":
                self.assertEqual((d / name / (key + ".bin")).read_bytes(), plan.sector(pair, key))
        self.assertNotEqual(self.command("--out", d).returncode, 0)
        self.assertEqual(plan.capture(d / "esp"), expected)

    def test_every_documented_route(self):
        routes = ("0000 1000 1100 1110 1111", "1000 0000", "1110 1100 0100 0000",
                  "1111 0111 0011 0001 0000")
        seen = set()
        for route in routes:
            previous = None
            for state in route.split():
                pair = plan.snapshot(self.before, self.after, state)
                self.assertEqual(plan.compare(self.before, self.after, pair), state)
                if previous:
                    changed = sum(x[i:i+B] != y[i:i+B] for x, y in zip(previous, pair)
                                  for i in range(0, len(x), B))
                    self.assertEqual(changed, 1)
                # At least one complete copy always survives a planned boundary.
                self.assertTrue(pair[0] in (self.before[0], self.after[0])
                                or pair[1] in (self.before[1], self.after[1]))
                seen.add(state)
                previous = pair
        self.assertEqual(seen, set(plan.STATES))

    def test_drift_and_torn_writes(self):
        x, y = self.before
        for i in range(11):
            observed = (change(x, B*i), y) if i < 6 else (x, change(y, B*(i-6)))
            with self.assertRaises(ValueError):
                plan.compare(self.before, self.after, observed)
        for i in range(1, 16):
            bad = self.after[1][:3200+i] + y[3200+i:]
            with self.assertRaises(ValueError):
                plan.compare(self.before, self.after, (x, bad))
        with self.assertRaises(ValueError):
            plan.compare(self.before, self.after, plan.snapshot(self.before, self.after, "1010"))

    def test_bad_source_and_early_stop(self):
        x, y = self.before
        for bad in (self.after, (change(x, 510), y), (x, change(y, 4*B+16)), (self.after[0], y)):
            with self.assertRaises(ValueError):
                plan.convert(bad)
        for i in (16, 25*128+16, 33*128+16, 33*128+32):
            changed = change(self.basic, i)
            with self.assertRaises(ValueError):
                plan.convert((x[:B] + header(changed) + changed, changed + header(changed, True)))
        (self.stock / "first.bin").write_bytes(x[:-1])
        out = self.stock / "bad"
        self.assertNotEqual(self.command("--out", out).returncode, 0)
        self.assertFalse(out.exists())

    def test_cli_requires_the_right_boundary(self):
        with TemporaryDirectory() as other:
            obs = Path(other).resolve()
            for filename, data in zip(("first.bin", "last.bin"), plan.snapshot(self.before, self.after, "1100")):
                (obs / filename).write_bytes(data)
            args = ["--observed", obs]
            self.assertEqual(self.command(*args).returncode, 3)
            self.assertEqual(self.command(*args, "--expect", "1100").returncode, 0)
            self.assertEqual(self.command(*args, "--expect", "1111").returncode, 1)
