#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compare existing, exact-length raw readback files to a trusted local plan."""
import argparse
import hashlib
import json
from pathlib import Path

from verify import BOOT_SIZE, SYSTEM_SIZE, WINDOWS_SIZE, check, plain, unique


def compare(plan, files, sizes=(WINDOWS_SIZE, SYSTEM_SIZE, BOOT_SIZE), width=128 << 20):
    records = iter(plan["readback_plan"])
    verified = 0
    for name, path, size, key in zip(("USERDATA", "SYSTEM", "BOOT"), files, sizes,
                                     ("USERDATA.img", "SYSTEM.img", "BOOT.tar/boot.img"), strict=True):
        plain(path, size)
        total = hashlib.sha256()
        with path.open("rb") as image:
            for offset in range(0, size, width):
                record = next(records, None)
                length = min(width, size - offset)
                check(record and (record["partition"], record["offset"], record["bytes"])
                      == (name, offset, length), "Missing or reordered range")
                piece = hashlib.sha256()
                remaining = length
                while remaining:
                    data = image.read(min(remaining, 4 << 20))
                    check(data, f"Short read of {name}")
                    total.update(data)
                    piece.update(data)
                    remaining -= len(data)
                check(piece.hexdigest() == record["sha256"], f"{name} mismatch at byte {offset}")
                verified += 1
            check(not image.read(1) and total.hexdigest() == plan["sha256"][key],
                  f"Wrong {name} image digest")
    end = object()
    check(next(records, end) is end, "Extra plan records")
    return verified


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "userdata", "system", "boot"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    try:
        plain(args.plan)
        check(args.plan.stat().st_size < 1 << 20, "Oversized plan")
        result = compare(json.loads(args.plan.read_bytes(), object_pairs_hook=unique), [args.userdata, args.system, args.boot])
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.exit(1, f"Readback failed. Stop and keep recovery available. {exc}\n")
    print(f"All {result} ranges and three full digests match the supplied files.")


if __name__ == "__main__":
    main()
