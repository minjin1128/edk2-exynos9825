# SPDX-License-Identifier: MIT
"""Build the bounded FAT32 volume. All I/O is on ordinary files."""
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from drivers.storage import prepare as storage

SIZE = 1 << 30
BLOCK = 4096
CHUNK = 128 << 10


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def regular(path):
    require(not path.is_symlink() and path.is_file(), f"Expected a regular file: {path}")
    return path


def sha(path):
    h = hashlib.sha256()
    with regular(path).open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def collect(esp, sdi, wim, fixed):
    require(esp.is_dir() and not esp.is_symlink(), "Missing ESP export")
    files = {"boot/boot.sdi": regular(sdi), "sources/boot.wim": regular(wim)}
    known = {s.casefold(): s for s in [*fixed, "EFI/Microsoft/Boot/BCD"]}
    seen = set()
    for item in sorted(esp.rglob("*")):
        name = item.relative_to(esp).as_posix()
        parts = name.split("/")
        require(parts[0].lower() == "efi" and not item.is_symlink()
                and all(re.fullmatch(r"[A-Za-z0-9_{][A-Za-z0-9_{}.-]*", s)
                        and not s.endswith(".") for s in parts)
                and name.lower() not in seen, f"Unexpected or duplicate ESP path: {name}")
        seen.add(name.lower())
        if not item.is_dir():
            files[known.get(name.lower(), name)] = regular(item)
    require("EFI/Microsoft/Boot/BCD" in files, "Missing BCD")
    for name, expected in fixed.items():
        require(name in files and files[name].stat().st_size == expected["bytes"]
                and sha(files[name]) == expected["sha256"], f"Wrong 23H2 input: {name}")
    require(sum(p.stat().st_size for p in files.values()) < SIZE - 0x220000, "ESP too large")
    return files


def offsets(image, sizes):
    primary, backup = storage.sectors(image, SIZE // BLOCK, (0, 6))
    require(primary == backup and storage.fat(primary) == 0x1234abcd, "SYSTEM BPB mismatch")
    with image.open("rb") as f:
        f.seek(32 * BLOCK)
        fat = f.read(256 * BLOCK)
        require(fat == f.read(len(fat)), "FAT copies differ")

        def address(cluster):
            require(2 <= cluster < 2 + (SIZE - 0x220000) // BLOCK, "Invalid cluster")
            return 0x220000 + (cluster - 2) * BLOCK

        def next_cluster(c):
            address(c)
            return struct.unpack_from("<I", fat, c * 4)[0] & 0x0fffffff

        def find(cluster, key, directory):
            seen = set()
            while cluster < 0x0ffffff8:
                require(cluster not in seen, "Directory loop")
                seen.add(cluster)
                f.seek(address(cluster))
                block = f.read(BLOCK)
                for index in range(0, BLOCK, 32):
                    e = block[index:index+32]
                    if not e[0]:
                        raise ValueError(f"Missing {key!r}")
                    if e[:11] == key and not e[11] & 8 and bool(e[11] & 16) == directory:
                        c = int.from_bytes(e[20:22], "little") << 16
                        return c | int.from_bytes(e[26:28], "little"), int.from_bytes(e[28:], "little")
                cluster = next_cluster(cluster)
            raise ValueError(f"Missing {key!r}")

        result = {}
        for name, folder, key in [("boot/boot.sdi", b"BOOT       ", b"BOOT    SDI"),
                                  ("sources/boot.wim", b"SOURCES    ", b"BOOT    WIM")]:
            parent, _ = find(2, folder, True)
            first, size = find(parent, key, False)
            require(size == sizes[name] and size, f"Incorrect {name} length")
            count = (size + BLOCK - 1) // BLOCK
            for c in range(first, first + count - 1):
                require(next_cluster(c) == c + 1, f"Fragmented {name}")
            require(next_cluster(first + count - 1) >= 0x0ffffff8, "Unexpected FAT tail")
            result[name] = address(first)
        return result


def seal(path):
    full, table = hashlib.sha256(), hashlib.sha256()
    with regular(path).open("rb") as f:
        for _ in range(SIZE // CHUNK):
            chunk = f.read(CHUNK)
            require(len(chunk) == CHUNK, "Short SYSTEM")
            full.update(chunk)
            table.update(hashlib.sha256(chunk).digest())
        require(not f.read(1), "Long SYSTEM")
    return full.hexdigest(), table.hexdigest()


def create(image, files):
    with image.open("xb") as f:
        f.truncate(SIZE)
    subprocess.run(["mkfs.fat", "-F", "32", "-s", "1", "-S", "4096", "-R", "32",
                    "-i", "1234abcd", "-n", "N976NSYSTEM", image], check=True)
    dirs = {p.as_posix() for name in files for p in Path(name).parents if p != Path(".")}
    for name in sorted(dirs, key=lambda x: (x.count("/"), x)):
        subprocess.run(["mmd", "-i", image, "::/" + name], check=True)
    for name, source in sorted(files.items()):
        subprocess.run(["mcopy", "-i", image, source, "::/" + name], check=True)
    subprocess.run(["fsck.fat", "-n", image], check=True)
    with tempfile.TemporaryDirectory() as folder:
        readback = Path(folder) / "readback"
        for name, source in sorted(files.items()):
            subprocess.run(["mcopy", "-i", image, "::/" + name, readback], check=True)
            require(sha(readback) == sha(source), f"FAT readback differs: {name}")
            readback.unlink()
    positions = offsets(image, {k: v.stat().st_size for k, v in files.items()})
    full, table = seal(image)
    return {"offsets": positions, "image": full, "table": table, "files_checked": len(files)}
