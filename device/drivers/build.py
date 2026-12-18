#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Recreate ARM64 driver sources and build a locally signed N976N package set."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from xml.etree import ElementTree as ET

import wifi_inputs

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
HIST = ROOT / "experimental/sec89-2026-11-16/source/n976n-bringup"
MALI = ROOT / "experimental/sec90-mali-g76/source/mmu6/irq"
DSDT = ROOT / "firmware/g76j/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl"
WDK = "10.0.28000.0"
TARGETS = {
    "storage": ("N976nUfs", "NNUF0078", "0.89.2.18"),
    "gpio": ("N976nTouchGpio", "NNTC0091", "0.90.1.2"),
    "touch": ("N976nTouchIrq", "NNTC0092", "0.0.90.5"),
    "buttons": ("N976nKeyGpio", "NNBK0090", "0.90.1.1"),
    "battery": ("N976nBattery", "NNBT0089", "0.89.0.606"),
    "mali": ("N976nMaliIrq", "N97G0004", "0.90.1.16"),
    "wifi": ("N976nWlanSta", "N97W0005", "0.90.4.26"),
}
SUFFIXES = {".c", ".cpp", ".h", ".inc", ".inf", ".vcxproj", ".asm"}


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def sources(key):
    directory = {"mali": MALI, "battery": HIST / "windows/sec89-charge-control3-fix1"}.get(key, HERE / key)
    files = {p.name: p for p in directory.iterdir() if p.suffix in SUFFIXES}
    if key == "battery":
        for p in (HIST / "common").glob("*/*.[ch]"):
            require("common/" + p.name not in files, "duplicate battery dependency")
            files["common/" + p.name] = p
        files["kernel-portable/stdint.h"] = directory / "kernel-portable/stdint.h"
    return files


def inventory():
    paths = [HERE / "sign.ps1", HERE / "SignatureReadOnly.cs", HERE / "wifi_inputs.py"]
    for key in TARGETS:
        if key != "storage":  # HIDDEN1 has a separate media-bound inventory
            paths.extend(sources(key).values())
    for path in paths:
        require(path.is_file() and not path.is_symlink(), path.name)
    return {p.relative_to(ROOT).as_posix(): digest(p) for p in sorted(paths)}


def stage_sources(work, args):
    expected = json.loads((HERE / "inputs.json").read_bytes())
    require(inventory() == expected["sha256"], "public driver inputs differ from inputs.json")
    if args.storage_source:
        subprocess.run([sys.executable, "-B", HERE / "storage/prepare.py",
                        "--verify", args.storage_source], check=True)
    folders = {}
    for key in TARGETS:
        if key == "storage" and not args.storage_source:
            continue
        if args.storage_only and key != "storage":
            continue
        if key in args.omit:
            continue
        if key == "wifi" and not args.wifi_stock and not args.check:
            continue
        src = sources(key)
        if key == "storage":
            receipt = json.loads((args.storage_source / "storage-inputs.json").read_bytes())
            src = {name: args.storage_source / name for name in receipt["sha256"]}
        folder = work / key
        folder.mkdir()
        for item, path in src.items():
            dest = folder / item
            dest.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(path, dest)
            if key == "storage":
                require(digest(dest) == receipt["sha256"][item], "storage source changed")
        if key == "gpio":
            contract = work / "sec90-touch-irq1-trace1"
            contract.mkdir()
            for header in ("N976nTouchPinInterface.h", "Irq1Trace.h"):
                shutil.copyfile(HERE / "touch" / header, contract / header)
        if key == "wifi" and args.wifi_stock:
            wifi_inputs.prepare(args.wifi_stock, folder)
        missing = set(wifi_inputs.GENERATED) if key == "wifi" and not args.wifi_stock else set()
        inspect_project(key, folder, missing)
        folders[key] = folder
    return folders


def inspect_project(key, folder, pending):
    name, hid, version = TARGETS[key]
    inf = (folder / (name + ".inf")).read_text(encoding="utf-8-sig")
    ids = re.findall(r"(?im)^%[^=\r\n]+%\s*=\s*[^,\r\n]+,\s*ACPI\\(\w+)\s*$", inf)
    require(ids == [hid] and "," + version in inf, "binding or version " + key)
    require(f'Name (_HID, "{hid}")' in DSDT.read_text(encoding="utf-8"), "firmware HID " + key)
    require(re.search(r"(?im)^CatalogFile\s*=\s*" + name + r"\.cat\s*$", inf), "catalog " + key)
    project = ET.parse(folder / (name + ".vcxproj"))
    ns = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}
    for field, expected in (("TargetName", name), ("WindowsTargetPlatformVersion", WDK),
                            ("SignMode", "Off"), ("PlatformToolset", "WindowsKernelModeDriver10.0")):
        require(project.findtext(".//m:" + field, namespaces=ns) == expected, key + " " + field)
    required = set()
    for item in project.findall(".//m:ClCompile[@Include]", ns):
        source = folder / item.get("Include").replace("\\", "/")
        if not source.is_file():
            required.add(source.name)
    require(required == pending, f"{key} compile inputs {required}")
    for path in folder.rglob("*"):
        if path.suffix not in (".c", ".cpp", ".h", ".inc"):
            continue
        for include in re.findall(r'(?m)^\s*#\s*include\s+"([^"]+)"', path.read_text(encoding="utf-8-sig")):
            if key == "touch" and include == "reshub.h":
                continue  # WDK resource hub header
            if key == "battery" and include == "tests/WdkBatteryStub.h":
                continue  # N976N_BATTERY_HOST_TEST only
            candidates = [path.parent, folder, folder / "common", folder / "kernel-portable"]
            require(any((p / include.replace("\\", "/")).is_file() for p in candidates),
                    f"{key}/{path.name} missing {include}")
    print("PASS", key, name, version, hid, "pending owner Wi-Fi inputs" if pending else "source closure")


def validate_pe(path, signed):
    image = path.read_bytes()
    pe, = struct.unpack_from("<I", image, 60)
    machine, sections = struct.unpack_from("<HH", image, pe + 4)
    size, = struct.unpack_from("<H", image, pe + 20)
    opt = pe + 24
    require(image[:2] == b"MZ" and image[pe:pe+4] == b"PE\0\0" and machine == 0xAA64, "expected ARM64 PE")
    require(size >= 152 and sections and struct.unpack_from("<H", image, opt)[0] == 0x20B, "PE32+")
    off, length = struct.unpack_from("<II", image, opt + 144)
    require((off > 0 and length > 8 and off + length == len(image)) if signed else (off == length == 0),
            "certificate directory")
    for n in range(sections):
        flags, = struct.unpack_from("<I", image, opt + size + 40*n + 36)
        require(flags & 0xA0000000 != 0xA0000000, "writable executable section")


def build(folders, args, work):
    require(os.name == "nt", "use Windows for the WDK build")
    msbuild = shutil.which("MSBuild.exe")
    require(msbuild, "run in a Visual Studio developer shell")
    bundle = work / "packages"
    bundle.mkdir()
    for key, folder in folders.items():
        name = TARGETS[key][0]
        subprocess.run([msbuild, name + ".vcxproj", "/t:Rebuild", "/nologo", "/v:minimal",
                        "/p:Configuration=Release", "/p:Platform=ARM64", "/p:SignMode=Off",
                        "/p:WindowsTargetPlatformVersion=" + WDK, "/p:EnableInf2Cat=false",
                        "/p:PreferredToolArchitecture=" + args.host_arch,
                        "/p:OutDir=bin\\", "/p:IntDir=obj\\"], check=True, cwd=folder)
        sysfile = folder / "bin" / (name + ".sys")
        validate_pe(sysfile, False)
        dest = bundle / key
        dest.mkdir()
        shutil.copyfile(sysfile, dest / sysfile.name)
        shutil.copyfile(folder / (name + ".inf"), dest / (name + ".inf"))
    subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-File", HERE / "sign.ps1",
                    "-Packages", bundle, "-HostArch", args.host_arch], cwd=work, check=True)
    expected = ["N976nDevelopment.cer"]
    for key in folders:
        name = TARGETS[key][0]
        validate_pe(bundle / key / (name + ".sys"), True)
        expected.extend([f"{key}/{name}.inf", f"{key}/{name}.sys", f"{key}/{name}.cat"])
    actual = {p.relative_to(bundle).as_posix(): digest(p) for p in bundle.rglob("*") if p.is_file()}
    require(sorted(k.lower() for k in actual) == sorted(k.lower() for k in expected), "package inventory")
    result = {"profile": "SM-N976N-G76J-23H2", "packages": list(folders), "sha256": actual,
              "storage_inputs_sha256": digest(args.storage_source / "storage-inputs.json"),
              "inputs_sha256": digest(HERE / "inputs.json"), "wdk": WDK}
    shutil.copytree(bundle, args.out)
    for item, sha in actual.items():
        require(digest(args.out / item) == sha, "package copy " + item)
    (args.out / "packages.json").write_bytes((json.dumps(result, indent=2) + "\n").encode())
    print("PASS signed development packages", args.out)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="stage and validate inputs without building or signing")
    ap.add_argument("--storage-source", type=Path, help="HIDDEN1 directory from storage/prepare.py")
    ap.add_argument("--storage-only", action="store_true")
    ap.add_argument("--omit", action="append", choices=["battery", "mali"], default=[],
                    help="skip an optional experiment, repeat to omit both")
    ap.add_argument("--wifi-stock", type=Path, help="private directory with the three HXJ2 vendor files")
    ap.add_argument("--host-arch", choices=("arm64", "x64"), default="arm64")
    ap.add_argument("--out", type=Path, help="fresh private directory outside the checkout")
    args = ap.parse_args()
    if args.storage_only and (args.wifi_stock or not args.storage_source):
        ap.error("--storage-only requires --storage-source and excludes --wifi-stock")
    if args.check and args.out:
        ap.error("--check does not produce a package")
    if not args.check:
        if not args.storage_source or not args.out:
            ap.error("building requires --storage-source and --out")
        args.out = args.out.resolve()
        require(not args.out.exists() and ROOT not in args.out.parents, "use a fresh output outside the checkout")
    with tempfile.TemporaryDirectory(prefix="n976n-") as work:
        folders = stage_sources(Path(work), args)
        if not args.check:
            build(folders, args, Path(work))


if __name__ == "__main__":
    main()
