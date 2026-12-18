#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Test the original HIDDEN1 read projection against synthetic in-memory data."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory
from zlib import crc32

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent / "source"
BLOCK = 4096
LAST = 0x3fffff
BASIC = bytes.fromhex("a2a0d0ebe5b9334487c068b6b72699c7")
ESP = bytes.fromhex("28732ac11ff8d211ba4b00a0c93ec93b")
COMPONENTS = ("N976nGptVolumeView.c", "N976nUfsCore.c", "N976nUfsLease.c", "N976nUfsScsi.c")


def check(condition, message):
    if not condition:
        raise ValueError(message)


def header(side, array_crc, length):
    data = bytearray(BLOCK)
    here, other, array = (LAST, 1, LAST - 4) if side else (1, LAST, 2)
    struct.pack_into("<8sIIIIQQQQ16sQIII", data, 0,
                     b"EFI PART", 0x10000, length, 0, 0, here, other, 6, LAST - 5,
                     b"ANDROID MMC DISK", array, 128, 128, array_crc)
    struct.pack_into("<I", data, 16, crc32(data[:length]))
    return data


def tables(projected, mismatch):
    # The rules are model constants from the driver. The contents of both
    # headers and all entries are generated here, never read from a drive.
    text = (SOURCE / "N976nGptVolumeView.c").read_text(encoding="utf-8")
    rules = re.findall(r'\{ "(\w*)", (\d+), (\d+) \}', text)
    check(len(rules) == 33 and rules[25] == ("", "0", "0"), "unexpected policy")
    entries = bytearray(128 * 128)

    def entry(i, kind, uid, name, start, count, flags=0):
        struct.pack_into("<16s16sQQQ72s", entries, 128*i, kind, uid, start,
                         start + count - 1, flags, name.encode("utf-16le"))

    for i, (name, start, blocks) in enumerate(rules):
        if i == 25:
            entry(i, ESP, b"TEST-ESP-VOLUME", "system", 100000, 500000)
            continue
        uid = b"ANDROID " + name.encode("ascii")[:8]
        if mismatch and i == 0:
            name = "unexpected"
        hidden = projected and not (mismatch and i == 0)
        entry(i, BASIC, uid, name, int(start), int(blocks), (1 << 62) if hidden else 0)
    entry(33, BASIC, b"TEST-USER-VOLUME", "userdata", 0x300000,
          0x10000 if projected else 0x20000)
    crc = crc32(entries)
    length = 92 if projected else 128
    return bytes(header(False, crc, length) + entries + entries + header(True, crc, length))


def build(tmp, cc, sanitize):
    # Supply only four artificial compile-time bounds. These two headers are
    # intentionally insufficient for volume admission or a miniport build.
    guard = """#if !defined(HIDDEN1_HOST_ONLY) || defined(_KERNEL_MODE) || defined(_WIN32)
#error Host-only test limits
#endif
"""
    (tmp / "N976nUfsNtfsExpected.h").write_text(guard + """
#define NUF_NTFS_PARTITION_START_LBA 0x300000U
#define NUF_NTFS_IMAGE_BLOCKS 0x10000U
""")
    (tmp / "N976nUfsSystem.h").write_text(guard + """
#define NUF_SYSTEM_PARTITION_START 100000U
#define NUF_SYSTEM_VOLUME_BLOCKS 65536U
""")
    exe = tmp / "fixture"
    flags = ["-std=c11", "-DHIDDEN1_HOST_ONLY=1", "-Wall", "-Wextra",
             "-Wno-misleading-indentation", "-I", tmp, "-I", SOURCE]
    if sanitize:
        flags += ["-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    else:
        flags += ["-O2"]
    subprocess.run([cc, *flags, *(SOURCE / name for name in COMPONENTS),
                    HERE / "fixture.c", "-o", exe], cwd=tmp, check=True, timeout=90)
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="cc", help="C11 compiler name or absolute path")
    parser.add_argument("--sanitize", action="store_true", help="use ASan and UBSan")
    args = parser.parse_args()
    for name in ("N976nUfsNtfsExpected.h", "N976nUfsSystem.h"):
        check(not (SOURCE / name).exists(), "expected the public tree with synthetic media inputs only")
    inventory = HERE.parent / "manifest.json"
    for row in json.loads(inventory.read_text(encoding="utf-8"))["files"]:
        data = (HERE.parent / row["path"]).read_bytes()
        check(len(data) == row["bytes"] and hashlib.sha256(data).hexdigest() == row["sha256"],
              "manifest mismatch: " + row["path"])
    with TemporaryDirectory(prefix="hidden1-") as folder:
        exe = build(Path(folder), args.cc, args.sanitize)
        for different in (False, True):
            got = subprocess.check_output([exe], input=tables(False, different), timeout=20)
            check(got == tables(True, different), "projected metadata differs")
            print(f"Both GPT copies match. Hidden entries: {31 if different else 32}")
    print("PASS: metadata drift, write bounds, FUA and flush plans, lease ranges, 704 copy cases")


if __name__ == "__main__":
    main()
