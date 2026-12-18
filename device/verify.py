#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Read the three local outputs and write a matched-set SHA-256 receipt to stdout.

This checks the files against each other and against the current storage source
revision. It does not verify a signature chain, run Windows or probe a device.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import tarfile

sys.dont_write_bytecode = True
if __package__:
    from .drivers.storage import prepare
else:
    from drivers.storage import prepare

BOOT_SIZE = 55 << 20
SYSTEM_SIZE = 1 << 30
WINDOWS_SIZE = 64 << 30
CERTIFICATE = "N976nDevelopment.cer"
PROFILE = "SM-N976N-G76J-23H2"
DEVICES = {
    "storage": "NNUF0078", "a55": "NNDF0090", "battery": "NNBT0089",
    "buttons": "NNBK0090", "gpio": "NNTC0091", "touch": "NNTC0092",
    "wifi": "N97W0005", "mali": "N97G0004",
}


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def unique(items):
    result = {}
    for name, value in items:
        check(name not in result, f"Duplicate JSON key {name!r}")
        result[name] = value
    return result


def plain(path, size=None):
    check(not path.is_symlink() and path.is_file(), f"Expected an ordinary file {path.name}")
    info = path.stat()
    if size is not None:
        check(info.st_size == size, f"Expected {size} bytes in {path.name}")
    return info


def receipt(path):
    check(plain(path).st_size <= 4 << 20, f"Oversized {path.name}")
    data = path.read_bytes()
    obj = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique)
    check(isinstance(obj, dict), f"Expected an object in {path.name}")
    return obj, prepare.digest(data)


class Ranges:
    """Partition-relative digests for an operator's independent readback."""
    def __init__(self, name, width=128 << 20):
        self.name = name
        self.width = width
        self.count = 0
        self.start = 0
        self.part = hashlib.sha256()
        self.records = []

    def update(self, data):
        while data:
            n = min(len(data), self.width - self.count)
            self.part.update(data[:n])
            self.count += n
            data = data[n:]
            if self.count == self.width:
                self.finish()

    def finish(self):
        if self.count:
            self.records.append(dict(partition=self.name, offset=self.start, bytes=self.count,
                                     sha256=self.part.hexdigest()))
            self.start += self.count
            self.count = 0
            self.part = hashlib.sha256()
        return self.records


def stream(source, count, h, payload=None, ranges=None):
    while count:
        chunk = source.read(min(count, 4 << 20))
        check(chunk, "Unexpected end of input")
        h.update(chunk)
        if ranges is not None:
            ranges.update(chunk)
        if payload is not None:
            payload.update(chunk)
        count -= len(chunk)


def verify_file(path, expected, size=None, member=None, table=None, ranges=None):
    """Hash a file, optionally also checking a single flat TAR member in one pass."""
    before = plain(path, size)
    check(before.st_size > 0, f"Empty {path.name}")
    full = hashlib.sha256()
    content_hash = None
    with path.open("rb") as src:
        if table is not None:
            check(before.st_size % (128 << 10) == 0, "Wrong SYSTEM seal extent")
            seal = hashlib.sha256()
            for _ in range(before.st_size // (128 << 10)):
                chunk = src.read(128 << 10)
                check(len(chunk) == 128 << 10, "Short SYSTEM block")
                full.update(chunk)
                if ranges is not None:
                    ranges.update(chunk)
                seal.update(hashlib.sha256(chunk).digest())
            check(table == seal.hexdigest(), "SYSTEM seal table mismatch")
        elif member is None:
            stream(src, before.st_size, full, ranges=ranges)
        else:
            name, length = member
            remaining = before.st_size - 512 - length
            check(1024 <= remaining <= (1 << 20) and remaining % 512 == 0,
                  f"Unexpected TAR size in {path.name}")
            header = src.read(512)
            info = tarfile.TarInfo.frombuf(header, "utf-8", "strict")
            check(info.name == name and info.type in (tarfile.REGTYPE, tarfile.AREGTYPE)
                  and not info.linkname and info.size == length,
                  f"Expected only {name} in {path.name}")
            full.update(header)
            payload = hashlib.sha256()
            stream(src, length, full, payload, ranges)
            content_hash = payload.hexdigest()
            end = src.read(remaining)
            check(end == bytes(remaining), f"Extra member or nonzero TAR tail in {path.name}")
            full.update(end)
        after = os.fstat(src.fileno())
        check(not src.read(1) and os.path.samestat(before, after)
              and (before.st_size, before.st_mtime_ns) == (after.st_size, after.st_mtime_ns),
              f"File changed while reading {path.name}")
    check(expected == full.hexdigest(), f"SHA-256 mismatch in {path.name}")
    return content_hash or full.hexdigest()


def services(records):
    check(isinstance(records, list) and records, "Missing offline UFS service")
    for item in records:
        check(item["start"] == 0 and item["type"] == 1 and item["group"].casefold() == "scsi miniport",
              "Incorrect UFS boot service")
        check(re.fullmatch(r"ControlSet\d{3}", item["control_set"])
              and re.fullmatch(r"(?:\\SystemRoot\\)?System32\\DriverStore\\FileRepository\\"
                               r"n976nufs\.inf_arm64_[0-9a-f]+\\N976nUfs\.sys", item["image"], re.I),
              "Unexpected UFS service path")


def check_packages(folder, packages, servicing, hashes):
    check(packages["profile"] == PROFILE, "Different driver profile")
    keys = packages["packages"]
    check(isinstance(keys, list) and "storage" in keys and len(set(keys)) == len(keys)
          and set(keys) <= DEVICES.keys(), "Invalid or incomplete package list")
    check("touch" not in keys or "gpio" in keys, "Touch needs the GPIO package")
    files = packages["sha256"]
    check(isinstance(files, dict) and len(files) == 1 + 3 * len(keys),
          "Wrong package inventory size")
    hashes[CERTIFICATE] = verify_file(folder / CERTIFICATE, files[CERTIFICATE])
    check(hashes[CERTIFICATE] == servicing["certificate_sha256"], "Certificate mismatch")
    served = servicing["packages"]
    check(isinstance(served, list) and len(served) == len(keys), "Different offline package count")
    for name in keys:
        sub = folder / name
        check(not sub.is_symlink() and sub.is_dir(), f"Missing directory {name}")
        parts = {}
        for rel, sha in files.items():
            if not rel.startswith(name + "/"):
                continue
            leaf = rel[len(name) + 1:]
            check(re.fullmatch(r"[A-Za-z0-9_.-]+\.(?:inf|sys|cat)", leaf, re.I),
                  f"Invalid file name in {name}")
            suffix = leaf[-3:].lower()
            check(suffix not in parts, f"Duplicate {suffix} in {name}")
            parts[suffix] = leaf
            hashes[rel] = verify_file(sub / leaf, sha)
        check(set(parts) == {"inf", "sys", "cat"}, f"Incomplete package {name}")
        check(set(p.name for p in sub.iterdir()) == set(parts.values()), f"Unlisted files in {name}")
        rows = [row for row in served if row["inf"].casefold() == parts["inf"].casefold()]
        check(len(rows) == 1, f"No unique offline installation of {name}")
        row = rows[0]
        check(row["binding_checked"] is True and row["hardware_id"].upper() == "ACPI\\" + DEVICES[name]
              and re.fullmatch(r"oem[0-9]+\.inf", row["published"], re.I)
              and row["catalog_sha256"] == files[name + "/" + parts["cat"]],
              f"Offline binding or catalog differs for {name}")
        if name == "storage":
            check(row["version"] == "0.89.2.18" and row["boot_critical"] is True
                  and parts["inf"].lower() == "n976nufs.inf"
                  and files["storage/" + parts["inf"]] == prepare.digest((prepare.HERE / "N976nUfs.inf").read_bytes())
                  and parts["sys"].lower() == "n976nufs.sys"
                  and parts["cat"].lower() == "n976nufs.cat"
                  and servicing["ufs_sys_sha256"] == files["storage/" + parts["sys"]],
                  "Wrong boot storage package")
    services(servicing["ufs_service"])


def verify(media, packages, windows):
    for directory in (media, packages, windows):
        check(directory.is_dir() and not directory.is_symlink(), f"Expected a directory {directory}")
    userdata = Ranges("USERDATA")
    fat = Ranges("SYSTEM")
    boot = Ranges("BOOT")
    hashes = {}
    manifest, hashes["media.json"] = receipt(media / "media.json")
    build, hashes["packages.json"] = receipt(packages / "packages.json")
    service, hashes["servicing.json"] = receipt(windows / "servicing.json")
    # Refuse malformed receipts before the full 64 GiB scan.
    digest_text = service.get("userdata_sha256")
    check(isinstance(digest_text, str) and re.fullmatch("[0-9a-f]{64}", digest_text),
          "Expected one USERDATA SHA-256 string in servicing.json. Re-run offline installation in a fresh directory.")
    check(manifest["profile"] in ("SM-N976N-23H2-G76J", "SM-N976N-23H2-CONTROL6"),
          "Different media profile")
    if manifest["profile"].endswith("CONTROL6"):
        check("mali" not in build["packages"] and service["g76j_translation"] is False,
              "The six-core profile excludes G76J translation and Mali")
    check(type(manifest["serial_kd"]) is bool and type(service["g76j_translation"]) is bool
          and (not service["g76j_translation"] or manifest["serial_kd"]),
          "The G76J translation profile requires the corresponding KD1 media")
    check(service["packages_sha256"] == hashes["packages.json"], "Package receipt differs")
    for field in ("bcd_sha256", "marker_sha256"):
        check(re.fullmatch("[0-9a-f]{64}", manifest[field]) and manifest[field] == service[field],
              f"Media and Windows disagree on {field}")
    check_packages(packages, build, service, hashes)
    image = windows / "USERDATA.img"
    check(service["bytes"] == WINDOWS_SIZE, "Unexpected USERDATA length in servicing.json")
    plain(image, WINDOWS_SIZE)
    primary = windows / "ntfs-primary.bin"
    backup = windows / "ntfs-backup.bin"
    check(manifest["ntfs_sha256"] == service["primary_sha256"] == service["backup_sha256"], "Wrong base NTFS sector")
    with image.open("rb") as src:
        for path, key, pos in [(primary, "primary_sha256", 0), (backup, "backup_sha256", WINDOWS_SIZE - 4096)]:
            hashes[path.name] = verify_file(path, service[key], 4096)
            src.seek(pos)
            check(src.read(4096) == path.read_bytes(), f"Wrong embedded {path.name}")
    system = media / "SYSTEM.img"
    plain(system, SYSTEM_SIZE)
    ntfs = primary.read_bytes()
    check(prepare.le(ntfs, 28, 4) == 0x222200 and prepare.le(ntfs, 72, 8) != 0,
          "Wrong NTFS partition start or serial")
    first, second = prepare.sectors(system, SYSTEM_SIZE // 4096, (0, 6))
    check(first == second and prepare.fat(first) == 0x1234abcd, "Unexpected SYSTEM boot sectors")
    headers = prepare.bindings(system, primary, backup)
    digest = prepare.digest(prepare.receipt_bytes({**prepare.published(), **headers}))
    check(digest == build["storage_inputs_sha256"] == service["storage_inputs_sha256"],
          "Storage build does not match this source revision and volume pair")

    files = manifest["files"]
    check(files["SYSTEM.img"] == manifest["system"]["image"], "Wrong sealed image digest")
    hashes["SYSTEM.img"] = verify_file(system, files["SYSTEM.img"], SYSTEM_SIZE, table=manifest["system"]["table"], ranges=fat)
    for archive, name, size in [("BOOT.tar", "boot.img", BOOT_SIZE), ("SYSTEM.tar", "system.img", SYSTEM_SIZE)]:
        payload = verify_file(media / archive, files[archive], member=(name, size),
                              ranges=boot if name == "boot.img" else None)
        hashes[archive] = files[archive]
        hashes[archive + "/" + name] = payload
    check(hashes["BOOT.tar/boot.img"] == manifest["boot_img_sha256"], "BOOT member digest mismatch")
    check(hashes["SYSTEM.tar/system.img"] == hashes["SYSTEM.img"], "SYSTEM archive contains a different image")
    hashes["USERDATA.img"] = verify_file(image, service["userdata_sha256"], WINDOWS_SIZE, ranges=userdata)
    return {"profile": manifest["profile"], "sha256": hashes, "storage_inputs_sha256": digest,
            "readback_plan": userdata.finish() + fat.finish() + boot.finish(),
            "template": manifest.get("template", "unknown"), "hardware_verified": False,
            "packages": sorted(build["packages"]), "serial_kd": manifest["serial_kd"],
            "g76j_translation": service["g76j_translation"],
            "marker_sha256": manifest["marker_sha256"], "bcd_sha256": manifest["bcd_sha256"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("media", "packages", "windows"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--out", type=Path, help="new UTF-8 JSON file instead of stdout")
    args = parser.parse_args()
    try:
        report = verify(args.media, args.packages, args.windows)
        if args.out:
            with args.out.open("x", encoding="utf-8") as out:
                json.dump(report, out, indent=2, sort_keys=True)
                out.write("\n")
            print(f"Matched local files, {len(report['readback_plan'])} readback ranges. {args.out}")
            return
    except (OSError, TypeError, AttributeError, KeyError, ValueError, tarfile.TarError) as error:
        parser.exit(1, f"Matched-set verification failed: {error}\n")
    print(json.dumps(report, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
