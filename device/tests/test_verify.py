#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Small synthetic end-to-end fixtures. The actual CLI has fixed geometry."""
import hashlib
import io
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import tarfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import verify

digest = verify.prepare.digest


def store(folder, leaf, data):
    (folder / leaf).write_bytes(data)
    return digest(data)


def record(folder, leaf, obj):
    return store(folder, leaf, json.dumps(obj, sort_keys=True).encode("utf-8"))


def archive(name, content):
    file = io.BytesIO()
    with tarfile.open(fileobj=file, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        header = tarfile.TarInfo(name)
        header.size = len(content)
        tar.addfile(header, io.BytesIO(content))
    return file.getvalue()


def block(ntfs):
    data = bytearray(4096)
    data[510:512] = b"\x55\xaa"
    data[11:14] = b"\x00\x10\x01"
    if ntfs:
        data[3:11] = b"NTFS    "
        data[28:32] = (0x222200).to_bytes(4, "little")
        data[40] = 15
        data[48] = 3
        data[56] = 5
        data[72:80] = b"EXAMPLE1"
    else:
        data[14:17] = b"\x20\x00\x02"
        data[21] = 0xf8
        data[32] = 64
        data[37] = 1
        data[44] = 2
        data[48] = 1
        data[50] = 6
        data[66] = 0x29
        data[67:71] = (0x1234abcd).to_bytes(4, "little")
    return bytes(data)


class MatchedSet(unittest.TestCase):
    def setUp(self):
        reduced = patch.multiple(verify, BOOT_SIZE=8192, SYSTEM_SIZE=64*4096, WINDOWS_SIZE=16*4096)
        sizes = patch.multiple(verify.prepare, FAT_BLOCKS=64, NTFS_BLOCKS=16)
        for item in (reduced, sizes):
            item.start()
            self.addCleanup(item.stop)
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.paths = self.m, self.p, self.w = [root / k for k in ["media", "packages", "windows"]]
        for folder in self.paths:
            folder.mkdir()
        (self.p / "storage").mkdir()
        src = verify.prepare.HERE
        n, f, boot = block(True), block(False), b"B" * 8192
        self.system = f + bytes(4096*5) + f + bytes(4096*57)
        fs = {
            "BOOT.tar": store(self.m, "BOOT.tar", archive("boot.img", boot)),
            "SYSTEM.tar": store(self.m, "SYSTEM.tar", archive("system.img", self.system)),
            "SYSTEM.img": store(self.m, "SYSTEM.img", self.system),
        }
        table = digest(b"".join(hashlib.sha256(self.system[i:i+131072]).digest() for i in (0, 131072)))
        shared = {"marker_sha256": digest(b"marker"), "bcd_sha256": digest(b"bcd")}
        self.media = dict(shared, serial_kd=True, files=fs, profile="SM-N976N-23H2-G76J", boot_img_sha256=digest(boot),
                          system={"image": fs["SYSTEM.img"], "table": table}, ntfs_sha256=digest(n))
        primary = store(self.w, "ntfs-primary.bin", n)
        backup = store(self.w, "ntfs-backup.bin", n)
        userdata = store(self.w, "USERDATA.img", n + bytes(14*4096) + n)
        headers = verify.prepare.bindings(self.m / "SYSTEM.img", self.w / "ntfs-primary.bin",
                                          self.w / "ntfs-backup.bin")
        verify.prepare.prepare(root / "inputs", headers)
        inputs = digest((root / "inputs/storage-inputs.json").read_bytes())
        cert = store(self.p, verify.CERTIFICATE, b"fixture certificate")
        driver = store(self.p, "storage/N976nUfs.sys", b"fixture driver")
        catalog = store(self.p, "storage/n976nufs.cat", b"fixture catalog")
        inf = store(self.p, "storage/N976nUfs.inf", (src / "N976nUfs.inf").read_bytes())
        self.packages = {"profile": verify.PROFILE, "storage_inputs_sha256": inputs, "packages": ["storage"],
                         "sha256": {verify.CERTIFICATE: cert, "storage/N976nUfs.sys": driver,
                                    "storage/n976nufs.cat": catalog, "storage/N976nUfs.inf": inf}}
        service = dict(control_set="ControlSet001", start=0, type=1, group="SCSI Miniport",
                       image=r"\SystemRoot\System32\DriverStore\FileRepository\n976nufs.inf_arm64_ab12\N976nUfs.sys")
        binding = dict(inf="N976nUfs.inf", hardware_id=r"ACPI\NNUF0078", published="oem1.inf",
                       binding_checked=True, boot_critical=True, catalog_sha256=catalog, version="0.89.2.18")
        self.windows = dict(shared, g76j_translation=True, bytes=65536, certificate_sha256=cert, ufs_sys_sha256=driver,
                            primary_sha256=primary, backup_sha256=backup, userdata_sha256=userdata,
                            storage_inputs_sha256=inputs, packages=[binding], ufs_service=[service])
        self.save()

    def save(self):
        record(self.m, "media.json", self.media)
        self.windows["packages_sha256"] = record(self.p, "packages.json", self.packages)
        record(self.w, "servicing.json", self.windows)

    def test_matched_set(self):
        def snapshot():
            return {p: (p.stat().st_mtime_ns, digest(p.read_bytes()))
                    for folder in self.paths for p in folder.rglob("*") if p.is_file()}
        before = snapshot()
        out = verify.verify(*self.paths)
        self.assertEqual(before, snapshot())
        self.assertEqual(out["sha256"]["USERDATA.img"], self.windows["userdata_sha256"])
        self.assertEqual(out["sha256"]["SYSTEM.tar/system.img"], digest(self.system))

    def test_malformed_export_digest(self):
        valid = self.windows["userdata_sha256"]
        # A PowerShell cleanup cmdlet can emit a second object alongside the hash.
        for bad in ([valid, {"Attached": False}], [valid], valid[:-1], None):
            with self.subTest(bad=bad):
                self.windows["userdata_sha256"] = bad
                self.save()
                with self.assertRaisesRegex(ValueError, "one USERDATA SHA-256 string"):
                    verify.verify(*self.paths)

    def test_control_profile(self):
        self.media["profile"] = "SM-N976N-23H2-CONTROL6"
        self.windows["g76j_translation"] = True
        self.save()
        with self.assertRaisesRegex(ValueError, "six-core"):
            verify.verify(*self.paths)
        self.windows["g76j_translation"] = False
        self.save()
        report = verify.verify(*self.paths)
        self.assertEqual(report["profile"], self.media["profile"])
        self.assertFalse(report["hardware_verified"])
        self.assertEqual([r["partition"] for r in report["readback_plan"]], ["USERDATA", "SYSTEM", "BOOT"])

    def test_wrong_user_data(self):
        img = self.w / "USERDATA.img"
        for offset in (0, 5000, 65535):
            with self.subTest(offset=offset):
                raw = img.read_bytes()
                modified = bytearray(raw)
                modified[offset] ^= 1
                img.write_bytes(modified)
                with self.assertRaises(ValueError):
                    verify.verify(*self.paths)
                img.write_bytes(raw)

    def test_catalog_driver_and_cert(self):
        for leaf in self.packages["sha256"]:
            with self.subTest(leaf=leaf):
                raw = (self.p / leaf).read_bytes()
                store(self.p, leaf, raw + b"x")
                with self.assertRaises(ValueError):
                    verify.verify(*self.paths)
                store(self.p, leaf, raw)

    def test_receipts_and_binding(self):
        for obj, key, value in [
            (self.media, "serial_kd", False),
            (self.media, "marker_sha256", digest(b"x")),
            (self.media, "bcd_sha256", digest(b"x")),
            (self.windows["ufs_service"][0], "start", 3),
            (self.windows["packages"][0], "boot_critical", False),
            (self.windows["packages"][0], "binding_checked", False),
            (self.windows["packages"][0], "hardware_id", r"ACPI\OTHER"),
            (self.media["system"], "table", digest(b"x")),
            (self.media, "boot_img_sha256", digest(b"x")),
        ]:
            with self.subTest(key=key):
                old = obj[key]
                obj[key] = value
                self.save()
                with self.assertRaises(ValueError):
                    verify.verify(*self.paths)
                obj[key] = old
        self.packages["storage_inputs_sha256"] = self.windows["storage_inputs_sha256"] = digest(b"other")
        self.save()
        with self.assertRaisesRegex(ValueError, "source revision"):
            verify.verify(*self.paths)

    def test_bad_archive(self):
        for payload in [archive("other", self.system), archive("system.img", bytes(len(self.system))),
                        archive("system.img", self.system) + bytes(511) + b"x"]:
            self.media["files"]["SYSTEM.tar"] = store(self.m, "SYSTEM.tar", payload)
            self.save()
            with self.assertRaises(ValueError):
                verify.verify(*self.paths)

    def test_incomplete_and_duplicate_receipts(self):
        store(self.p, "packages.json", b'{"sha256": 0, "sha256": 1}')
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            verify.verify(*self.paths)
        self.save()
        store(self.p, "storage/extra.sys", b"x")
        with self.assertRaisesRegex(ValueError, "Unlisted"):
            verify.verify(*self.paths)


if __name__ == "__main__":
    unittest.main()
