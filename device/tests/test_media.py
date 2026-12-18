# SPDX-License-Identifier: MIT
"""Public smoke tests. No vendor binaries, real hives or disk identifiers."""
import hashlib
from pathlib import Path
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import media
import system_image as si


class Media(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.temp = Path(tmp.name)
        self.esp = self.temp / "esp"
        self.files = {}
        for name, count in [(media.MANAGER, 65536), (media.BCD, 16384),
                            (media.BOOT + "Fonts/wgl4_boot.ttf", 50080),
                            (media.BOOT + "Fonts/segoe_slboot.ttf", 102980),
                            (media.BOOT + "Fonts/segmono_boot.ttf", 45852),
                            ("boot/boot.sdi", 8192), ("sources/boot.wim", 24000)]:
            path = (self.esp if name.startswith("EFI/") else self.temp) / name
            path.parent.mkdir(exist_ok=True, parents=True)
            prefix = b"\0\1\0\0" if name.endswith(".ttf") else b"regf" if name == media.BCD else b"MZ"
            path.write_bytes(prefix.ljust(count, b"X"))
            self.files[name] = path

    def test_esp_policy(self):
        paths = self.esp, self.files["boot/boot.sdi"], self.files["sources/boot.wim"]
        self.assertEqual(si.collect(*paths, {}), self.files)
        with self.assertRaises(ValueError):
            si.collect(*paths, media.PROFILE["files"])
        (self.esp / "EFI/alias").symlink_to(self.files[media.BCD])
        with self.assertRaises(ValueError):
            si.collect(*paths, {})

    def test_template_opt_in(self):
        # Synthetic components exercise the opt-in policy separately from AVB parsing.
        parsed = {"header": bytearray(2048), "ramdisk": b"\x1f\x8b\x08" + bytes(10),
                  "properties": [bytes(32) + key + b"\0" + value + b"\0"
                                 for key, value in [(b"com.android.build.boot.os_version", b"16"),
                                                    (b"com.android.build.boot.fingerprint",
                                                     b"samsung/lineage_d2x/d2x:16/example")]]}
        digest = hashlib.sha256(b"fixture").hexdigest()
        with patch.object(media, "parse_template", return_value=parsed):
            with self.assertRaisesRegex(ValueError, "independently"):
                media.check_template(b"fixture")
            with self.assertRaisesRegex(ValueError, "digest"):
                media.check_template(b"fixture", "a"*64)
            with self.assertRaisesRegex(ValueError, "header"):
                media.check_template(b"fixture", digest)

    def test_archive(self):
        for i, source in enumerate((b"data", bytearray(b"data"), self.files[media.BCD])):
            destination = self.temp / f"{i}.tar"
            self.assertEqual(media.archive(destination, "boot.img", source), si.sha(destination))
            with tarfile.open(destination) as archive:
                self.assertEqual(archive.getnames(), ["boot.img"])
            with self.assertRaises(FileExistsError):
                media.archive(destination, "boot.img", source)

    def test_volume_binding(self):
        pkg = self.temp / "pkg"
        shutil.copytree(media.g76j.HERE / media.g76j.PKG / "Include", pkg / "Include")
        primary = bytearray(4096)
        primary[28:32] = (0x222200).to_bytes(4, "little")
        with self.assertRaises(ValueError):
            media.check_ntfs(primary, primary)
        primary[72:80] = bytes(range(1, 9))
        media.check_ntfs(primary, primary)
        with self.assertRaises(ValueError):
            media.check_ntfs(primary, bytes(4096))
        seal = dict(image="1b"*32, table="5e"*32, offsets={"boot/boot.sdi": 4096,
                                                           "sources/boot.wim": 8192})
        volume, manager = media.bind(pkg, self.files, seal, primary)
        self.assertEqual(volume[0x7f000:0x7f000+len(manager)], manager)
        self.assertEqual(volume.count(self.files[media.BCD].read_bytes()), 1)
        self.assertIn("0x807060504030201ULL", (pkg / "Include/UserdataNtfsManifest.h").read_text())
        self.assertIn("0x2000ULL", (pkg / "Include/SystemRuntimeFiles.h").read_text())
        self.files[media.BOOT + "Fonts/segoe_slboot.ttf"].write_bytes(b"bad")
        with self.assertRaises(ValueError):
            media.bind(pkg, self.files, seal, primary)

    @unittest.skipUnless(all(shutil.which(t) for t in ("mkfs.fat", "mmd", "mcopy", "fsck.fat")),
                         "Ubuntu dosfstools and mtools needed")
    def test_system_readback(self):
        image = self.temp / "SYSTEM.img"
        got = si.create(image, self.files)
        self.assertEqual(got["files_checked"], len(self.files))
        self.assertEqual(got["image"], si.sha(image))
        with image.open("rb+") as f:
            for name, offset in got["offsets"].items():
                expected = self.files[name].read_bytes()
                f.seek(offset)
                self.assertEqual(hashlib.sha256(f.read(len(expected))).digest(),
                                 hashlib.sha256(expected).digest())
            f.seek(6 * si.BLOCK + 67)
            f.write(b"\0")
        with self.assertRaisesRegex(ValueError, "BPB mismatch"):
            si.offsets(image, {})


if __name__ == "__main__":
    unittest.main()
