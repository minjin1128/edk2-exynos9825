#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Read-only comparison of the private Windows base, BPBs and exported BCD."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

DEVICE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(DEVICE))
from drivers.storage.prepare import ntfs

SECTOR = 4096
SIZE = 64 << 30
OFFSET = 0x222200 * SECTOR
MARKER = 'N976N23H2.ID'
MARKER_BYTES = b'N976N SEC90 / 23H2 22631.7714 / Professional / CPU0-5'


def require(value, message):
    if not value:
        raise ValueError(message)


def sha(path):
    require(path.is_file() and not path.is_symlink(), f"Expected regular input {path.name}")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(4 << 20), b""):
            digest.update(data)
    return digest.hexdigest()


def sectors(first, last):
    for data in (first, last):
        require(len(data) == SECTOR and data[510:512] == b"\x55\xaa", "Sector length/signature")
        require(int.from_bytes(data[28:32], "little") * SECTOR == OFFSET, "NTFS hidden sectors")
        ntfs(data)
    require(first == last and any(first[72:80]), "The NTFS copies differ or the serial is empty")


def inspect_bcd(path, serial):
    import bcd
    from Registry import Registry
    info = bcd.inspect_store(path, "\\" + MARKER)
    require(not info["matched_vm_devices"], "Temporary disk reference")
    require(not any(info["resume_recovery_links"].values()), "Temporary resume/recovery binding")
    hive = Registry.Registry(str(path))

    def elements(key):
        root = hive.open("Objects\\" + key + "\\Elements")
        return {int(k.name(), 16): k.value("Element").value() for k in root.subkeys()}

    loader = elements(info["default_loader"])
    require(loader.get(0x260000A0, b"\0") == bytes([serial]), "Unexpected kernel debugger mode")
    if serial:
        dbg = elements("{4636856e-540f-4170-a130-a84776f4c654}")
        require(loader.get(0x26000024) == b"\x01", "Unexpected crash restart policy")
        for field, expected in [(0x15000011, 0), (0x15000013, 1), (0x15000014, 115200)]:
            require(dbg.get(field) == expected.to_bytes(8, "little"), "KD1 serial settings differ")


def check_base(base, full):
    profile = json.loads((DEVICE / "profile.json").read_bytes())
    receipt = json.loads((base / "base.json").read_bytes())
    store = base / "bcd.json"
    require(receipt["wim_sha256"] == profile["install_wim"], "Unexpected install.wim")
    require(receipt["bcd_metadata_sha256"] == sha(store), "Changed BCD receipt")
    require((receipt["offset"], receipt["bytes"], receipt["sector"], receipt["index"]) ==
            (OFFSET, SIZE, SECTOR, 3), "Image geometry or index")
    info = json.loads(store.read_bytes())
    require(info["marker"] == MARKER and info["marker_sha256"] == hashlib.sha256(MARKER_BYTES).hexdigest(),
            "Unexpected marker")
    require(info["device"] == info["osdevice"] == "locate=\\" + MARKER and info["index"] == 3
            and info["locale"] == "ko-KR" and info["testsigning"] and info["offline_mode"]
            and not info["bootex"], "Boot receipt policy")
    esp = base / "esp-export"
    for name, expected in profile["files"].items():
        if name.startswith("EFI/"):
            require(sha(esp / name) == expected["sha256"], f"ESP mismatch in {name}")
    loader = esp / "EFI/Microsoft/Boot/BCD"
    require(info["boot_manager_sha256"] == profile["files"]["EFI/Boot/bootaa64.efi"]["sha256"],
            "Unexpected boot manager receipt")
    require(info["bcd_sha256"] == sha(loader), "Changed BCD")
    inspect_bcd(loader, info["serial_kd"])
    primary, backup = (base / f"ntfs-{label}.bin" for label in ("primary", "backup"))
    require(sha(primary) == receipt["primary_sha256"] and sha(backup) == receipt["backup_sha256"],
            "Changed boot records")
    sectors(primary.read_bytes(), backup.read_bytes())
    if full:
        require(sha(base / "windows.vhdx") == receipt["vhdx_sha256"], "Changed Windows VHDX")
    print("PASS base receipts, ESP, native BCD, paired NTFS sectors" + (", VHDX" if full else ""))


def self_test():
    good = bytearray(SECTOR)
    good[3:11] = b"NTFS    "
    good[510:512] = b"\x55\xaa"
    for off, width, value in [(11, 2, SECTOR), (13, 1, 1), (28, 4, OFFSET // SECTOR),
                              (40, 8, SIZE // SECTOR - 1), (48, 8, 786432), (56, 8, 2), (72, 8, 1)]:
        good[off:off + width] = value.to_bytes(width, "little")
    sectors(good, good)
    rejected = 0
    for offset in (3, 11, 13, 28, 40, 48, 56, 72, 510):
        bad = good.copy()
        bad[offset] ^= 1
        for pair in [(good, bad), (bad, good)]:
            try:
                sectors(*pair)
            except ValueError:
                rejected += 1
    require(rejected == 18, "Sector rejection regression")
    print("PASS synthetic 4Kn sector pair and 18 one-sided mutations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, help="directory produced by New-Base.ps1")
    parser.add_argument("--full", action="store_true", help="also hash the detached VHDX")
    options = parser.parse_args()
    if options.full and not options.base:
        parser.error("--full requires --base")
    self_test()
    if options.base:
        check_base(options.base, options.full)
