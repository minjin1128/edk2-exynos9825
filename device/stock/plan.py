#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Worked example for the SM-N976N stock guide. Local 24/20 KiB file pairs only.

Prepare reference bytes or compare a fresh capture. No device access, partition
editor, firmware, automatic repair or write transport is included.
"""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import struct
import sys
from zlib import crc32

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import check_layout as gpt
from check_layout import BLOCK, require

ROOT = Path(__file__).resolve().parents[2]
TYPE = 25 * gpt.ENTRY.size
# Key order is also the four-bit comparison order. 0 = original, 1 = ESP.
SECTORS = {"B": (1, 0), "H": (1, 4), "P": (0, 2), "M": (0, 1)}
STATES = ("0000", "1000", "1100", "1110", "1111", "0100", "0111", "0011", "0001")


def capture(folder):
    paths = [folder / "first.bin", folder / "last.bin"]
    a, b = [gpt.inspect_file(p) for p in paths]
    require((a.st_size, b.st_size) == (6 * BLOCK, 5 * BLOCK), "Need the exact 24 and 20 KiB pair")
    return gpt.window(paths[0], a, "first"), gpt.window(paths[1], b, "last")


def new_header(block, table):
    out = bytearray(block)
    struct.pack_into("<I", out, 88, crc32(table))
    struct.pack_into("<I", out, 16, 0)
    struct.pack_into("<I", out, 16, crc32(out[:512]))
    return bytes(out)


def convert(pair):
    first, last = pair
    gpt.protective_mbr(first[:BLOCK])
    primary, backup = first[BLOCK:2*BLOCK], last[-BLOCK:]
    table = first[2*BLOCK:]
    require(table == last[:-BLOCK], "Different GPT arrays")
    disk, size = gpt.header(primary, table, False)
    require(size == 512 and gpt.header(backup, table, True) == (disk, size),
            "Expected two matching Samsung headers with HeaderSize 512")
    require(table[TYPE:TYPE+16] == gpt.BASIC, "Need the original Basic Data SYSTEM pair")
    require(table[33*128+16:33*128+32] == b"ANDROID userdata",
            "Different original USERDATA identity")
    changed = table[:TYPE] + gpt.ESP + table[TYPE+16:]
    # Validate all 34 slots and their ranges using the actual destination policy.
    require(gpt.entries(changed, disk) == 32, "HIDDEN1 would not match all 32 slots")
    p = new_header(primary, changed)
    b = new_header(backup, changed)
    require(gpt.header(p, changed, False) == gpt.header(b, changed, True) == (disk, size),
            "Invalid destination header")
    return first[:BLOCK] + p + changed, changed + b


def sector(pair, key):
    side, index = SECTORS[key]
    return pair[side][index*BLOCK:(index+1)*BLOCK]


def snapshot(original, esp, state):
    pair = [bytearray(side) for side in original]
    for bit, (key, (side, index)) in zip(state, SECTORS.items(), strict=True):
        if bit == "1":
            pair[side][index*BLOCK:(index+1)*BLOCK] = sector(esp, key)
    return tuple(bytes(side) for side in pair)


def compare(original, esp, observed):
    matches = [s for s in STATES if observed == snapshot(original, esp, s)]
    require(len(matches) == 1, "Unknown, torn or ambiguous GPT. Stop and preserve both captures.")
    return matches[0]


def export(directory, original, esp):
    parent = directory.parent.resolve(strict=True)
    require(not parent.is_relative_to(ROOT) and directory.name not in ("", ".", ".."),
            "Use a new private directory outside this checkout")
    directory = parent / directory.name
    directory.mkdir(mode=0o700)
    hashes = []
    for name, pair in (("original", original), ("esp", esp)):
        folder = directory / name
        folder.mkdir(mode=0o700)
        files = {"first.bin": pair[0], "last.bin": pair[1]}
        files.update({key + ".bin": sector(pair, key) for key in SECTORS})
        for filename, data in files.items():
            path = folder / filename
            with path.open("xb") as f:
                f.write(data)
            path.chmod(0o400)
            require(path.read_bytes() == data, "Failed local output comparison")
            hashes.append(f"{sha256(data).hexdigest()}  {name}/{filename}\n")
    dest = directory / "esp"
    require(gpt.check_layout(dest / "first.bin", dest / "last.bin")["complete_match"],
            "Destination file pair failed the deployed layout checks")
    with (directory / "SHA256SUMS").open("x", encoding="ascii", newline="\n") as f:
        f.writelines(hashes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original", type=Path, required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path, help="new directory under a private, existing parent")
    mode.add_argument("--observed", type=Path, help="new capture directory containing first.bin and last.bin")
    parser.add_argument("--expect", choices=STATES, help="require this exact B H P M state")
    args = parser.parse_args()
    if os.name != "posix":
        parser.error("Run on the Linux host with local files")
    if args.expect and not args.observed:
        parser.error("--expect requires --observed")
    try:
        original = capture(args.original)
        esp = convert(original)
        if args.out:
            export(args.out, original, esp)
            print("Local reference files only. Check SHA256SUMS. No phone was accessed.")
        else:
            state = compare(original, esp, capture(args.observed))
            print("B H P M =", state)
            if args.expect:
                require(state == args.expect, "Unexpected state. Stop.")
            elif state not in ("0000", "1111"):
                parser.exit(3, "Intermediate state. Do not boot or resume automatically.\n")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"GPT example stopped: {exc}\n")


if __name__ == "__main__":
    main()
