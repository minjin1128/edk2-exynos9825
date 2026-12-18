#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compare *existing files only* with the SM-N976N G76J 4Kn LUN 0 layout.

Supply the first and last 1 MiB of the same raw LUN, or the compact pair
(first 24 KiB including the protective MBR, last 20 KiB). Both inputs must
be ordinary local files. Mounted volumes and the Windows projected GPT are
unsuitable. No disk discovery, repair, sector writes or installation occurs.

Exit 0 means the checked layout and all 32 HIDDEN1 rules match. Exit 3 means
the partition layout matches but Android hiding is incomplete. Other nonzero
statuses indicate invalid inputs or a different partition layout. This check
cannot identify the actual device, prove snapshot freshness or validate PIT.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import sys
from uuid import UUID
from zlib import crc32

BLOCK = 4096
EDGE = 1 << 20
LAST = 0x3B94FFF
BASIC = UUID("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7").bytes_le
ESP = UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b").bytes_le
HEADER = struct.Struct("<8sIIIIQQQQ16sQIII")
ENTRY = struct.Struct("<16s16sQQQ72s")
POLICY = Path(__file__).resolve().parents[1] / "experimental/sec90-storage/source/N976nGptVolumeView.c"
POLICY_DIGEST = "7ff4719422de16893397bf21d7a56cd93eeb682f0c1b2f26aac057e23a0d412c"


def require(valid, reason):
    if not valid:
        raise ValueError(reason)


def inspect_file(path):
    # Reject Win32 device namespaces, reserved names, streams and UNC shares
    # before even inspecting metadata. No symlinks or directory junctions.
    if os.name == "nt":
        require(not str(path).startswith(("\\", "/")) and ":" not in str(path)[len(path.drive):],
                "Use ordinary local paths")
        for part in path.parts:
            require(not re.fullmatch(r"(?:con|prn|aux|nul|conin\$|conout\$|(?:lpt|com)[0-9¹²³])",
                                     part.split(".")[0].rstrip(" "), re.I), "Reserved device name")
    for part in reversed([path, *path.parents]):
        info = part.lstat()
        require(not stat.S_ISLNK(info.st_mode) and
                not getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT,
                "No symlinks or reparse points")
    require(stat.S_ISREG(info.st_mode), "Both inputs must be regular files")
    return info


def window(path, info, which):
    size = (6 if which == "first" else 5) * BLOCK
    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0)
    flags |= getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
    with os.fdopen(os.open(path, flags), "rb", buffering=0) as src:
        current = os.fstat(src.fileno())
        require(stat.S_ISREG(current.st_mode) and os.path.samestat(current, info),
                "Input changed before opening")
        if which == "last":
            src.seek(-size, os.SEEK_END)
        data = src.read(size)
        final = os.fstat(src.fileno())
    require(len(data) == size and info.st_size == final.st_size and info.st_mtime_ns == final.st_mtime_ns,
            "Input changed or short read")
    return data


def android_rules():
    # Use the exact model table consulted by hide_partition() in the miniport.
    source = POLICY.read_bytes()
    require(hashlib.sha256(source).hexdigest() == POLICY_DIGEST, "HIDDEN1 source changed")
    fields = re.findall(r'\{ "(\w*)", (\d+), (\d+) \}', source.decode("utf-8"))
    require(len(fields) == 33 and fields[25] == ("", "0", "0"), "Missing HIDDEN1 layout table")
    return {slot: (name, int(start), int(blocks)) for slot, (name, start, blocks)
            in enumerate(fields, 1) if name}


def protective_mbr(data):
    require(data[510:512] == b"\x55\xaa", "Missing protective MBR signature")
    entries = [data[i:i+16] for i in range(446, 510, 16) if any(data[i:i+16])]
    require(len(entries) == 1 and entries[0][0] == 0 and entries[0][4] == 0xee
            and struct.unpack_from("<II", entries[0], 8) == (1, LAST),
            "Expected one N976N protective MBR extent")


def header(block, table, backup):
    side = "Backup" if backup else "Primary"
    (magic, revision, length, checksum, reserved, here, other, first, last,
     disk, location, count, stride, array_crc) = HEADER.unpack_from(block)
    require(magic == b"EFI PART" and revision == 0x10000 and HEADER.size <= length <= BLOCK
            and not reserved and not any(block[HEADER.size:]), f"{side} GPT header format")
    require(crc32(block[:16] + bytes(4) + block[20:length]) == checksum, f"{side} GPT header CRC")
    expected = (LAST, 1, LAST-4) if backup else (1, LAST, 2)
    require((here, other, location) == expected, f"{side} GPT locations")
    require((first, last, count, stride) == (6, LAST-5, 128, ENTRY.size) and any(disk),
            f"{side} usable range, entry geometry or disk ID")
    require(crc32(table) == array_crc, f"{side} entry array CRC")
    return disk, length


def entries(table, disk):
    ranges = []
    identities = set()
    occupied = {}
    for slot, entry in enumerate(ENTRY.iter_unpack(table), 1):
        kind, uid, start, end, flags, name = entry
        if not any(kind):
            require(ENTRY.pack(*entry) == bytes(ENTRY.size), f"Nonempty unused slot {slot}")
            continue
        require(any(uid) and uid not in identities, f"Zero or duplicate partition ID at slot {slot}")
        identities.add(uid)
        require(6 <= start <= end <= LAST-5, f"Invalid extent at slot {slot}")
        require(all(end < a or start > b for a, b in ranges), f"Overlapping partition at slot {slot}")
        ranges.append((start, end))
        require(flags == 0, f"Unexpected attributes at slot {slot}")
        occupied[slot] = (kind, uid, start, end, name)

    require(set(occupied) == set(range(1, 35)), "Expected exactly the first 34 slots occupied")
    rules = android_rules()
    rules.update({26: ("system", 0x17A00, 0x182400), 34: ("userdata", 0x222200, 0x3972800)})
    hidden = 0
    for slot, (expected, start, blocks) in rules.items():
        kind, uid, a, b, name = occupied[slot]
        require(name == expected.encode("utf-16le").ljust(72, b"\0"), f"Unexpected name at slot {slot}")
        require((a, b) == (start, start + blocks - 1), f"Unexpected {expected} extent")
        if slot == 26:
            require(kind == ESP, "SYSTEM must already be an EFI System Partition")
            require(uid == b"ANDROID system\0\0", "Unexpected SYSTEM partition ID")
        else:
            require(kind == BASIC, f"Expected Basic Data at slot {slot}")
            matches = uid == b"ANDROID " + expected.encode("ascii")[:8].ljust(8, b"\0")
            if slot == 14:
                require(matches, "Unexpected BOOT partition ID")
            if slot != 34 and disk == b"ANDROID MMC DISK" and matches:
                hidden += 1
    return hidden


def check_layout(first, last):
    start, end = inspect_file(first), inspect_file(last)
    require(not os.path.samestat(start, end), "Supply distinct beginning and end snapshots")
    require((start.st_size, end.st_size) in ((EDGE, EDGE), (6*BLOCK, 5*BLOCK)),
            "Expected two 1 MiB files or the 24 KiB and 20 KiB pair")
    before, after = window(first, start, "first"), window(last, end, "last")
    protective_mbr(before[:BLOCK])
    primary, backup = before[2*BLOCK:], after[:-BLOCK]
    disk, length = header(before[BLOCK:2*BLOCK], primary, False)
    require(header(after[-BLOCK:], backup, True) == (disk, length), "Inconsistent GPT headers")
    require(primary == backup, "Inconsistent GPT entry arrays")
    count = entries(primary, disk)
    return {"profile": "SM-N976N-G76J", "logical_block_bytes": BLOCK, "last_lba": LAST,
            "occupied_slots": 34, "boot_slot": 14, "system_slot": 26, "userdata_slot": 34,
            "hidden1_matches": count, "complete_match": count == 32}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--first", required=True, type=Path, help="first 1 MiB or 24 KiB")
    parser.add_argument("--last", required=True, type=Path, help="last 1 MiB or 20 KiB")
    args = parser.parse_args()
    try:
        report = check_layout(args.first, args.last)
    except OSError:
        parser.exit(1, "Unable to read the two snapshots or published HIDDEN1 policy.\n")
    except ValueError as exc:
        parser.exit(1, f"GPT layout check failed: {exc}\n")
    print(json.dumps(report, sort_keys=True, indent=2))
    if not report["complete_match"]:
        parser.exit(3, "Layout matches but HIDDEN1 would leave some Android partitions visible.\n")


if __name__ == "__main__":
    main()
