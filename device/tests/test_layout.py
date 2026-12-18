#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Synthetic raw GPT pairs for the offline checker. Never reads a disk device."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from zlib import crc32

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import check_layout as layout

B = 4096
LAST = 62476287
DISK = b"ANDROID MMC DISK"


def table():
    values = layout.android_rules()
    values[26] = ("system", 96768, 1582080)
    values[34] = ("userdata", 2236928, 60237824)
    result = bytearray(16384)
    for i, (name, start, blocks) in values.items():
        struct.pack_into("<16s16sQQQ72s", result, (i-1)*128,
                         layout.ESP if i == 26 else layout.BASIC,
                         b"ANDROID " + name[:8].encode("ascii"), start, start+blocks-1,
                         0, name.encode("utf-16le"))
    return result


def header(array, backup=False, disk=DISK, override=None):
    block = bytearray(B)
    struct.pack_into("<8sIIIIQQQQ16sQIII", block, 0, b"EFI PART", 65536, 512, 0, 0,
                     LAST if backup else 1, 1 if backup else LAST, 6, LAST-5, disk,
                     LAST-4 if backup else 2, 128, 128, crc32(array))
    if override:
        offset, value = override
        block[offset] = value
    struct.pack_into("<I", block, 16, crc32(block[:512]))
    return block


class Layout(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.first = Path(temp.name).resolve() / "first.bin"
        self.last = self.first.with_name("last.bin")

    def pair(self, array=None, mirror=None, disk=DISK, edge=False, override=None, second_disk=None):
        array = table() if array is None else array
        mirror = array if mirror is None else mirror
        mbr = bytearray(B)
        mbr[510:512] = b"\x55\xaa"
        mbr[450] = 0xee
        struct.pack_into("<II", mbr, 454, 1, LAST)
        a = mbr + header(array, disk=disk, override=override) + array
        b = mirror + header(mirror, True, second_disk if second_disk is not None else disk)
        self.first.write_bytes(a.ljust(1 << 20, b"X") if edge else a)
        self.last.write_bytes(b.rjust(1 << 20, b"Y") if edge else b)

    def check(self):
        return layout.check_layout(self.first, self.last)

    def cli(self):
        return subprocess.run([sys.executable, "-B", layout.__file__, "--first", self.first,
                               "--last", self.last], text=True, capture_output=True, timeout=8)

    def test_both_formats_and_private_output(self):
        for edge in (False, True):
            self.pair(edge=edge)
            data = [p.read_bytes() for p in (self.first, self.last)]
            run = self.cli()
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)["hidden1_matches"], 32)
            self.assertNotIn("ANDROID", run.stdout)
            self.assertEqual(data, [p.read_bytes() for p in (self.first, self.last)])

    def test_mbr_and_crc(self):
        for target, offset in [(self.first, 450), (self.first, 462), (self.first, 510),
                               (self.first, B+16), (self.first, 2*B+140),
                               (self.last, 9), (self.last, 4*B+16)]:
            with self.subTest(target=target.name, offset=offset):
                self.pair()
                data = bytearray(target.read_bytes())
                data[offset] ^= 1
                target.write_bytes(data)
                with self.assertRaises(ValueError):
                    self.check()

    def test_header_semantics_with_valid_crc(self):
        for offset, value in [(24, 2), (32, 1), (40, 7), (72, 3), (80, 127), (84, 64), (95, 1)]:
            self.pair(override=(offset, value))
            with self.assertRaises(ValueError):
                self.check()
        self.pair(second_disk=b"B" * 16)
        with self.assertRaisesRegex(ValueError, "Inconsistent"):
            self.check()
        self.pair(disk=bytes(16))
        with self.assertRaises(ValueError):
            self.check()

    def test_geometry_and_identity_with_valid_crc(self):
        for slot, offset in [(14, 16), (14, 40), (26, 16), (26, 40), (26, 56),
                             (34, 32), (34, 48), (34, 72), (3, 56), (35, 16)]:
            with self.subTest(slot=slot, offset=offset):
                data = table()
                data[(slot-1)*128+offset] ^= 1
                self.pair(data)
                with self.assertRaises(ValueError):
                    self.check()
        data = table()
        data[25*128:25*128+16] = layout.BASIC
        self.pair(data)
        with self.assertRaisesRegex(ValueError, "EFI System Partition"):
            self.check()
        self.assertEqual(self.cli().returncode, 1)
        self.pair(mirror=data)
        with self.assertRaisesRegex(ValueError, "Inconsistent GPT entry arrays"):
            self.check()

    def test_overlap_and_duplicate(self):
        data = table()
        struct.pack_into("<Q", data, 128+32, 2175)
        self.pair(data)
        with self.assertRaisesRegex(ValueError, "Overlapping"):
            self.check()
        data = table()
        data[144:160] = data[16:32]
        self.pair(data)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.check()

    def test_dynamic_ids_and_hidden_predicate(self):
        data = table()
        data[33*128+16:33*128+32] = b"U"*16
        self.pair(data)
        self.assertTrue(self.check()["complete_match"])
        data[16:32] = b"A"*16
        self.pair(data)
        self.assertEqual(self.check()["hidden1_matches"], 31)
        self.pair(disk=b"T"*16)
        run = self.cli()
        self.assertEqual(run.returncode, 3)
        self.assertEqual(json.loads(run.stdout)["hidden1_matches"], 0)

    def test_exact_input_pairs(self):
        self.pair()
        with self.assertRaises(ValueError):
            layout.check_layout(self.first, self.first)
        self.first.write_bytes(bytes(1 << 20))
        with self.assertRaises(ValueError):
            self.check()
        with self.assertRaises(ValueError):
            layout.check_layout(self.first.parent, self.last)

    @unittest.skipIf(os.name == "nt", "POSIX named pipe and symlink")
    def test_reject_special_files_before_open(self):
        self.pair()
        pipe = self.last.with_name("pipe")
        os.mkfifo(pipe)
        link = self.last.with_name("link")
        link.symlink_to(self.last)
        for bad in (pipe, link):
            with self.assertRaises(ValueError):
                layout.check_layout(self.first, bad)


if __name__ == "__main__":
    unittest.main()
