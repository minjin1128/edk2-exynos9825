#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate sparse synthetic inputs, test header binding and exercise C checks."""

from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
import xml.etree.ElementTree as ET

import prepare


def sector(ntfs):
    data = bytearray(4096)
    data[510:512] = b"\x55\xaa"
    data[11:14] = b"\x00\x10\x01"
    if ntfs:
        data[3:11] = b"NTFS    "
        data[40:48] = (0xffffff).to_bytes(8, "little")
        data[48:56] = (12345).to_bytes(8, "little")
        data[56:64] = (17).to_bytes(8, "little")
        data[72:80] = b"SYNTHET1"
    else:
        data[14:17] = b"\x20\x00\x02"
        data[21] = 0xf8
        data[32:36] = (0x40000).to_bytes(4, "little")
        data[36:40] = (256).to_bytes(4, "little")
        data[44:52] = b"\x02\x00\x00\x00\x01\x00\x06\x00"
        data[66:71] = b"\x29TEST"
    return data


class Storage(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.out = self.base / "private sources"
        self.system = self.base / "SYSTEM.img"
        self.a = self.base / "ntfs-primary.bin"
        self.b = self.base / "ntfs-backup.bin"
        self.fat = sector(False)
        self.ntfs = sector(True)
        self.write_system()
        self.a.write_bytes(self.ntfs)
        self.b.write_bytes(self.ntfs)

    def write_system(self):
        with self.system.open("wb") as dst:
            dst.truncate(1 << 30)
            dst.write(self.fat)
            dst.seek(6 * 4096)
            dst.write(self.fat)

    def inputs(self):
        return prepare.bindings(self.system, self.a, self.b)

    def test_cli_and_project(self):
        cmd = [sys.executable, "-B", prepare.__file__]
        media = ["--system", self.system, "--ntfs-primary", self.a, "--ntfs-backup", self.b]
        subprocess.run([*cmd, *media, "--out", self.out], check=True)
        subprocess.run([*cmd, "--verify", self.out], check=True)
        subprocess.run([*cmd, *media, "--verify", self.out], check=True)
        with self.assertRaises(FileExistsError):
            prepare.prepare(self.out, self.inputs())
        root = ET.parse(self.out / "N976nUfs.vcxproj").getroot()
        for item in root.iter():
            if item.tag.split("}")[-1] in ("ClCompile", "ClInclude") and "Include" in item.attrib:
                self.assertTrue((self.out / item.attrib["Include"]).is_file())
        self.assertTrue((self.out / "N976nNcRanges.asm").is_file())
        (self.out / "N976nUfsSystem.h").write_text("damaged")
        with self.assertRaisesRegex(ValueError, "changed private source"):
            prepare.verify(self.out)

    def test_wrong_pair(self):
        prepare.prepare(self.out, self.inputs())
        self.ntfs[72] ^= 1
        self.b.write_bytes(self.ntfs)
        with self.assertRaisesRegex(ValueError, "BPBs"):
            self.inputs()
        self.a.write_bytes(self.ntfs)
        with self.assertRaisesRegex(ValueError, "wrong media binding"):
            prepare.verify(self.out, self.inputs())

    def test_ntfs_geometry_and_length(self):
        for offset in (3, 11, 13, 40, 510):
            bad = self.ntfs.copy()
            bad[offset] ^= 1
            self.b.write_bytes(bad)
            self.a.write_bytes(bad)
            with self.assertRaises(ValueError):
                self.inputs()
        self.a.write_bytes(self.ntfs[:-1])
        with self.assertRaisesRegex(ValueError, "4096-byte"):
            self.inputs()

    def test_fat_backup_and_size(self):
        with self.system.open("r+b") as f:
            f.seek(6 * 4096 + 67)
            f.write(b"X")
        with self.assertRaisesRegex(ValueError, "volume IDs"):
            self.inputs()
        self.fat[36] ^= 1
        self.write_system()
        with self.assertRaisesRegex(ValueError, "FAT32"):
            self.inputs()
        self.system.write_bytes(self.fat)
        with self.assertRaisesRegex(ValueError, "1073741824-byte"):
            self.inputs()

    def test_boot_code_changes(self):
        headers = self.inputs()
        self.ntfs[250:255] = b"ABCDE"
        self.b.write_bytes(self.ntfs)
        self.fat[260:265] = b"ABCDE"
        self.write_system()
        self.assertEqual(headers, self.inputs())

    @unittest.skipUnless(shutil.which("cc") and sys.platform != "win32", "requires POSIX cc")
    def test_c_admission(self):
        prepare.prepare(self.out, self.inputs())
        sources = sorted(p for p in self.out.glob("*.c")
                         if p.name not in ("N976nUfsScope.c", "N976nUfs.c"))
        self.assertEqual(len(sources), 6)
        exe = self.base / "admission"
        subprocess.run(["cc", "-std=c11", "-O2", "-I", self.out,
                        prepare.HERE / "admission.c", *sources, "-o", exe], check=True)
        subprocess.run([exe], input=self.fat * 2 + self.ntfs * 2, check=True)


if __name__ == "__main__":
    unittest.main()
