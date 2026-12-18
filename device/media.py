#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare matched G76J media from privately generated 23H2 files on Linux."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import sys
import tarfile
import tempfile
import zlib

from fat12 import make_volume
from system_image import collect, create, regular, require, sha, storage

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT / "firmware/g76j"))
import build as g76j
from elf import extract_elf
from pack_boot import package_probe, parse_template

PROFILE = json.loads((HERE / "profile.json").read_text())
BOOT = "EFI/Microsoft/Boot/"
BCD = BOOT + "BCD"
MANAGER = BOOT + "bootmgfw.efi"


def validate(base, files):
    from bcd import inspect_store, MARKER
    from windows.check import check_base
    check_base(base, False)
    record = json.loads(regular(base / "bcd.json").read_text(encoding="utf-8-sig"))
    policy = inspect_store(files[BCD], MARKER)
    require(not policy["matched_vm_devices"] and policy["locale"].lower() == "ko-kr",
            "BCD contains VM devices or wrong locale")
    expected = dict(device="locate=" + MARKER, osdevice="locate=" + MARKER, marker=MARKER[1:],
                    boot_manager_sha256=sha(files[MANAGER]), bcd_sha256=policy["sha256"],
                    index=3, locale="ko-KR", testsigning=True, offline_mode=True, bootex=False,
                    serial_kd=policy["serial_kd"])
    for key, value in expected.items():
        require(type(record.get(key)) is type(value) and record[key] == value,
                f"BCD receipt mismatch: {key}")
    require(re.fullmatch("[0-9a-f]{64}", record["marker_sha256"]), "Missing marker digest")
    sectors = []
    for name in ("ntfs-primary.bin", "ntfs-backup.bin"):
        block, = storage.sectors(regular(base / name), 1, (0,))
        storage.ntfs(block)
        sectors.append(block)
    check_ntfs(*sectors)
    return sectors[0], {k: record[k] for k in ("marker_sha256", "bcd_sha256", "serial_kd")}


def check_ntfs(primary, backup):
    require(primary == backup and storage.le(primary, 28, 4) == 0x222200
            and storage.le(primary, 72, 8) != 0, "Wrong NTFS backup, partition start or serial")


def array(data):
    return "{ " + ", ".join(f"0x{x:02x}" for x in data) + " }"


def update(path, replacements):
    source = path.read_text()
    for name, value in replacements.items():
        pattern = rf"^(#define {name}\s+|STATIC CONST UINT8 {name}\[32\] = ).+$"
        source, n = re.subn(pattern, lambda m: m[1] + value, source, flags=re.M)
        require(n == 1, f"Unexpected generated header layout: {name}")
    path.write_text(source)


def bind(pkg, files, sealed, primary):
    inc = pkg / "Include"
    bcd = files[BCD].read_bytes()
    manager = files[MANAGER].read_bytes()
    font, segoe, mono = [files[BOOT + "Fonts/" + f + ".ttf"].read_bytes()
                         for f in ("wgl4_boot", "segoe_slboot", "segmono_boot")]
    volume, meta = make_volume(boot_payload=manager, boot_bcd=bcd, boot_font=font,
                               boot_display_fonts={"segoe": segoe, "segmono": mono})
    (pkg / "BootMedia").mkdir(exist_ok=True)
    (pkg / "BootMedia/WindowsBootManager.efi").write_bytes(manager)
    (pkg / "BootMedia/BootMedia.fat").write_bytes(volume)
    params = {"MEDIA_EXPECTED_CRC32": zlib.crc32(volume), "WINDOWS_EXPECTED_CRC32": zlib.crc32(manager),
              "BCD_CRC32": zlib.crc32(bcd), "WINDOWS_OFFSET": meta["windows"]["file_offset"]}
    for item, (label, payload) in zip(meta["resources"],
                                      [("FONT", font), ("BCD", bcd), ("SEGOE", segoe), ("SEGMONO", mono)],
                                      strict=True):
        offset = item["file_offset"]
        require(volume[offset:offset+len(payload)] == payload, f"FAT12 mismatch: {label}")
        params[label + "_OFFSET"] = offset
        params[label + "_BYTES"] = len(payload)
    update(inc / "N976nBootMediaManifest.h", {"N976N_BOOT_" + k: f"0x{v:X}U" for k, v in params.items()})
    update(inc / "N976nSystemVolume.h", {"N976N_SYSTEM_VOLUME_BCD_BYTES": f"{len(bcd)}ULL"})
    digests = {"SealTable": sealed["table"], "SealImage": sealed["image"], "Bcd": sha(files[BCD])}
    positions = {}
    for name, label in (("boot/boot.sdi", "Sdi"), ("sources/boot.wim", "Wim")):
        with files[name].open("rb") as f:
            digests[label + "Header"] = hashlib.sha256(f.read(4096)).hexdigest()
        positions[f"N976N_SYSTEM_{label.upper()}_OFFSET"] = hex(sealed["offsets"][name]) + "ULL"
    update(inc / "SystemRuntimeFiles.h", positions)
    update(inc / "SystemVolumeSeal.h", {
        "N976N_SYSTEM_BCD_BYTES": f"{len(bcd)}ULL",
        **{"mN976nSystem" + k + "Sha256": array(bytes.fromhex(v)) + ";" for k, v in digests.items()}})
    (inc / "UserdataNtfsManifest.h").write_text(
        f"#define N976N_USERDATA_NTFS_SERIAL {hex(storage.le(primary, 72, 8))}ULL\n"
        "#define N976N_USERDATA_NTFS_TOTAL_SECTORS 0xffffffULL\n"
        f"STATIC CONST UINT8 mN976nUserdataBootSha256[32] = {array(hashlib.sha256(primary).digest())};\n"
        f"STATIC CONST UINT8 mN976nUserdataBpb[77] = {array(primary[3:80])};\n")
    return volume, manager


def archive(path, name, source):
    is_bytes = isinstance(source, (bytes, bytearray))
    digest = hashlib.sha256(source).hexdigest() if is_bytes else sha(source)
    with tarfile.open(path, "x", format=tarfile.USTAR_FORMAT) as tar:
        info = tarfile.TarInfo(name)
        info.size = len(source) if is_bytes else source.stat().st_size
        with (io.BytesIO(source) if is_bytes else source.open("rb")) as stream:
            tar.addfile(info, stream)
    with tarfile.open(path, "r:") as tar:
        members = tar.getmembers()
        require(len(members) == 1 and members[0].isfile() and members[0].name == name,
                "Unexpected tar layout")
        h = hashlib.sha256()
        with tar.extractfile(members[0]) as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        require(h.hexdigest() == digest, "Archive payload changed")
    return sha(path)


def check_template(data, expected=None):
    parsed = parse_template(data)
    digest = hashlib.sha256(data).hexdigest()
    if expected is not None:
        require(expected == digest, "Supplied template digest differs")
    if digest == PROFILE["boot_template"]:
        return "reference"
    require(expected, "Non-reference input needs an independently checked --other-d2x-sha256")
    # Retain the reference addresses, flags, board and exact command line.
    header = bytearray(parsed["header"])
    for start, size in [(8, 4), (16, 4), (44, 4), (576, 32)]:
        header[start:start+size] = bytes(size)
    require(hashlib.sha256(header).hexdigest() ==
            "8e46805cd958fedccc1eba3aa29ff28df84f97646ce535ff2dd4ceb9a843adfc",
            "Unexpected d2x boot header")
    tags = {}
    for item in parsed["properties"]:
        key, value, pad = item[32:].split(b"\0", 2)
        require(key not in tags and not pad.strip(b"\0"), "Ambiguous property")
        tags[key] = value
    require(len(tags) == 2 and tags.get(b"com.android.build.boot.os_version") == b"16"
            and tags.get(b"com.android.build.boot.fingerprint", b"").startswith(b"samsung/lineage_d2x/d2x:16/")
            and parsed["ramdisk"].startswith(b"\x1f\x8b\x08")
            and 0 < len(parsed["ramdisk"]) <= 2 << 20, "Expected a d2x Android 16 template")
    return "alternate-d2x-unverified"


def generate(args, stage, out):
    template = regular(args.template)
    require(template.stat().st_size == 55 << 20, "Expected a 55 MiB raw boot image")
    template_data = template.read_bytes()
    kind = check_template(template_data, args.other_d2x_sha256)
    files = collect(args.base / "esp-export", args.boot_sdi, args.boot_wim, PROFILE["files"])
    primary, receipt = validate(args.base, files)
    pkg = stage / g76j.PKG
    shutil.copytree(g76j.HERE / g76j.PKG, pkg)
    update(pkg / "Include/N976nWindowsConnection.h",
           {"N976N_WINDOWS_UART_DEBUG": str(int(receipt["serial_kd"]))})
    if args.profile == "control":
        from control import control
        control.apply(pkg)
        aml = control.tables(stage, pkg)
    else:
        aml = g76j.tables(stage, pkg)
    system = out / "SYSTEM.img"
    sealed = create(system, files)
    volume, manager = bind(pkg, files, sealed, primary)
    binaries = g76j.build(stage, args.jobs)
    fv = binaries[0].read_bytes()
    require(fv.count(volume) == 1 and fv.count(manager) == 2 and fv.count(aml.read_bytes()) == 1,
            "FAT12, Boot Manager or DSDT not present at expected multiplicity in FV")
    image, _, _ = extract_elf(binaries[-1].read_bytes())
    require(len(image) <= 0xc00000, "Oversized Image")
    boot, _ = package_probe(template_data, image)
    require(parse_template(boot)["kernel"] == image, "Reopened boot.img differs")
    require(sha(files[BCD]) == receipt["bcd_sha256"] and sha(system) == sealed["image"],
            "Input changed during firmware build")
    profile = "CONTROL6" if args.profile == "control" else "G76J"
    receipt.update(profile="SM-N976N-23H2-" + profile, ntfs_sha256=hashlib.sha256(primary).hexdigest(),
                   template=kind, template_sha256=hashlib.sha256(template_data).hexdigest(),
                   device_validated=False,
                   dsdt_sha256=sha(aml), fv_sha256=sha(binaries[0]), system=sealed,
                   boot_img_sha256=hashlib.sha256(boot).hexdigest(), image_bytes=len(image),
                   files={"SYSTEM.img": sealed["image"],
                          "SYSTEM.tar": archive(out / "SYSTEM.tar", "system.img", system),
                          "BOOT.tar": archive(out / "BOOT.tar", "boot.img", boot)})
    (out / "media.json").write_text(json.dumps(receipt, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("base", "template", "boot-sdi", "boot-wim", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--other-d2x-sha256", help="explicitly opt into an untested d2x template")
    parser.add_argument("--profile", choices=("g76j", "control"), default="g76j")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    require(1 <= args.jobs <= 64, "Expected 1..64 jobs")
    out = args.out.resolve()
    require(not args.out.is_symlink() and not out.exists() and out.parent.is_dir(), "Use a fresh output folder")
    require(not out.is_relative_to(ROOT) or out.is_relative_to(ROOT / "build")
            or out.is_relative_to(ROOT / ".inputs"), "Keep private output outside the source tree")
    os.umask(0o077)
    with tempfile.TemporaryDirectory(prefix="n976n-") as scratch:
        stage = Path(scratch)
        require(not any(c.isspace() for c in str(stage)), "Use TMPDIR without spaces")
        out.mkdir(mode=0o700)
        generate(args, stage, out)
    print("Media readback passed. Keep all outputs private.", out / "media.json")


if __name__ == "__main__":
    main()
