#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare a private HIDDEN1 WDK source directory for one matched volume pair."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import stat

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SOURCE = ROOT / "experimental/sec90-storage"
SECTOR = 4096
FAT_BLOCKS = 0x40000
NTFS_BLOCKS = 0x1000000
PROFILE = "SM-N976N-HIDDEN1-0.89.2.18"
PROJECT = ("N976nUfs.inf", "N976nUfs.vcxproj")
GENERATED = ("N976nUfsSystem.h", "N976nUfsNtfsExpected.h")
RECEIPT = "storage-inputs.json"


def require(ok, why):
    if not ok:
        raise ValueError(why)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def le(buf, start, size):
    return int.from_bytes(buf[start:start + size], "little")


def sectors(path, blocks, positions):
    """Accept a regular file only. No disk handles or implicit partition offsets."""
    path = Path(path)
    info = path.stat()
    require(stat.S_ISREG(info.st_mode) and info.st_size == blocks * SECTOR,
            f"expected a regular {blocks * SECTOR}-byte file for {path.name}")
    values = []
    with path.open("rb") as handle:
        before = os.fstat(handle.fileno())
        for pos in positions:
            handle.seek(pos * SECTOR)
            data = handle.read(SECTOR)
            require(len(data) == SECTOR and data[510:512] == b"\x55\xaa",
                    f"bad length or boot signature in {path.name}, sector {pos}")
            values.append(data)
        after = os.fstat(handle.fileno())
        require(os.path.samestat(before, info) and after.st_size == info.st_size and
                after.st_mtime_ns == info.st_mtime_ns, "volume input changed while reading")
    return values


def fat(block):
    # These constraints mirror the 1 GiB SYSTEM profile and system_boot().
    fields = [(11, 2, SECTOR), (13, 1, 1), (14, 2, 32), (16, 1, 2), (17, 2, 0),
              (19, 2, 0), (21, 1, 0xf8), (22, 2, 0), (28, 4, 0), (32, 4, FAT_BLOCKS),
              (36, 4, 256), (40, 2, 0), (42, 2, 0), (44, 4, 2), (48, 2, 1), (50, 2, 6),
              (66, 1, 0x29)]
    for offset, width, expected in fields:
        require(le(block, offset, width) == expected, f"unexpected FAT32 field at {offset}")
    return le(block, 67, 4)


def ntfs(block):
    require(block[3:11] == b"NTFS    ", "expected NTFS")
    for offset, width, expected in [(11, 2, SECTOR), (13, 1, 1), (14, 2, 0), (16, 1, 0),
                                    (17, 2, 0), (19, 2, 0), (22, 2, 0),
                                    (40, 8, NTFS_BLOCKS - 1)]:
        require(le(block, offset, width) == expected, f"unexpected NTFS field at {offset}")
    mft = le(block, 48, 8)
    mirror = le(block, 56, 8)
    require(0 < mft < NTFS_BLOCKS - 1 and 0 < mirror < NTFS_BLOCKS - 1 and mft != mirror,
            "invalid NTFS metadata cluster")
    return mft, mirror, le(block, 72, 8)


def header(prefix, fields, extra=""):
    guard = "N976N_UFS_" + prefix + "_H"
    defs = "".join(f"#define NUF_{prefix}_{key} 0x{value:X}{suffix}\n"
                   for key, value, suffix in fields)
    return (f"/* Private HIDDEN1 media binding. Do not publish. */\n"
            f"#ifndef {guard}\n#define {guard}\n{defs}{extra}#endif\n").encode("ascii")


def bindings(system, primary, backup):
    f0, f6 = sectors(system, FAT_BLOCKS, (0, 6))
    volume_id = fat(f0)
    require(volume_id == fat(f6), "SYSTEM primary and backup volume IDs differ")
    n0, = sectors(primary, 1, (0,))
    n1, = sectors(backup, 1, (0,))
    mft, mirror, serial = ntfs(n0)
    ntfs(n1)
    require(n0[3:80] == n1[3:80], "NTFS primary and backup BPBs differ")

    system_header = header("SYSTEM", [
        ("PARTITION_START", 0x17A00, "ULL"), ("PARTITION_BLOCKS", 0x182400, "ULL"),
        ("VOLUME_BLOCKS", FAT_BLOCKS, "ULL"), ("VOLUME_BYTES", FAT_BLOCKS * SECTOR, "ULL"),
        ("SECTOR_BYTES", SECTOR, "U"), ("CLUSTER_SECTORS", 1, "U"),
        ("RESERVED_SECTORS", 32, "U"), ("FAT_COPIES", 2, "U"), ("FAT_SECTORS", 256, "U"),
        ("ROOT_CLUSTER", 2, "U"), ("FSINFO_SECTOR", 1, "U"), ("BACKUP_SECTOR", 6, "U"),
        ("VOLUME_ID", volume_id, "U"),
    ])
    # The production boot() function compares exactly offsets 3..79. Omit the
    # jump, boot code, checksum and all remaining sector contents.
    bpb = bytes(3) + n0[3:80]
    rows = ["  " + ", ".join(f"0x{x:02X}" for x in bpb[i:i+8]) for i in range(0, 80, 8)]
    extra = "static const unsigned char NufNtfsExpectedBoot[80] = {\n" + ",\n".join(rows) + "\n};\n"
    ntfs_header = header("NTFS", [
        ("IMAGE_BYTES", NTFS_BLOCKS * SECTOR, "ULL"), ("BLOCK_BYTES", SECTOR, "ULL"),
        ("CLUSTER_BYTES", SECTOR, "ULL"), ("PARTITION_START_LBA", 0x222200, "ULL"),
        ("PARTITION_BLOCKS", 0x3972800, "ULL"), ("IMAGE_BLOCKS", NTFS_BLOCKS, "ULL"),
        ("BPB_SECTORS", NTFS_BLOCKS - 1, "ULL"), ("BACKUP_RELATIVE_LBA", NTFS_BLOCKS - 1, "ULL"),
        ("VOLUME_SERIAL", serial, "ULL"), ("MFT_LCN", mft, "ULL"),
        ("MFTMIRR_LCN", mirror, "ULL"),
    ], extra)
    return dict(zip(GENERATED, (system_header, ntfs_header)))


def published():
    files = {name: (HERE / name).read_bytes() for name in PROJECT}
    manifest = json.loads((SOURCE / "manifest.json").read_text(encoding="utf-8"))
    for row in manifest["files"]:
        rel = Path(row["path"])
        if rel.parent != Path("source"):
            continue
        require(rel.name not in files and rel.name not in GENERATED, "duplicate source")
        data = (SOURCE / rel).read_bytes()
        require(len(data) == row["bytes"] and digest(data) == row["sha256"],
                f"public source differs from its manifest: {rel.name}")
        files[rel.name] = data
    require(len(files) == len(PROJECT) + 20, "incomplete HIDDEN1 source inventory")
    return files


def receipt_bytes(files):
    record = {"profile": PROFILE, "sha256": {name: digest(data) for name, data in files.items()}}
    return (json.dumps(record, sort_keys=True, indent=2) + "\n").encode("utf-8")


def verify(folder, media=None):
    folder = Path(folder)
    record = json.loads((folder / RECEIPT).read_text(encoding="utf-8"))
    public = published()
    require(record["profile"] == PROFILE, "wrong storage profile")
    require(set(record["sha256"]) == set(public) | set(GENERATED), "unexpected receipt entries")
    for name, expected in record["sha256"].items():
        path = folder / name
        require(not path.is_symlink() and path.is_file(), f"missing regular file {name}")
        data = path.read_bytes()
        require(digest(data) == expected, f"changed private source file: {name}")
        if name in public:
            require(data == public[name], f"public source revision changed: {name}")
        elif media is not None:
            require(data == media[name], f"wrong media binding: {name}")


def prepare(out, media):
    out = Path(out).resolve()
    require(out != ROOT and ROOT not in out.parents, "use an output directory outside the checkout")
    files = {**published(), **media}
    out.mkdir(mode=0o700, parents=True, exist_ok=False)
    for name, data in files.items():
        with (out / name).open("xb") as dest:
            dest.write(data)
    # Write the receipt last. Its absence marks a partial directory.
    with (out / RECEIPT).open("xb") as dest:
        dest.write(receipt_bytes(files))
    verify(out, media)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--system", type=Path, help="raw 1 GiB SYSTEM.img")
    parser.add_argument("--ntfs-primary", type=Path, help="first NTFS sector")
    parser.add_argument("--ntfs-backup", type=Path, help="last NTFS sector")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path, help="new private directory outside the checkout")
    mode.add_argument("--verify", type=Path, help="existing prepared source directory")
    args = parser.parse_args()
    inputs = (args.system, args.ntfs_primary, args.ntfs_backup)
    if (args.out or any(inputs)) and not all(inputs):
        parser.error("supply --system, --ntfs-primary and --ntfs-backup together")
    try:
        media = bindings(*inputs) if all(inputs) else None
        if args.out:
            prepare(args.out, media)
        else:
            verify(args.verify, media)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"HIDDEN1 validation failed: {error}\n")
    print("HIDDEN1 source inventory verified." +
          (" Both volume bindings match." if media else " Volume inputs were not supplied."))


if __name__ == "__main__":
    main()
