# SPDX-License-Identifier: GPL-2.0-only
"""Check the publication and run CPU models or compile unsigned WDK targets."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parent
DRIVER = "N976nMaliIrq"


def require(ok, item):
    if not ok:
        raise SystemExit(f"FAILED {item}")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(manifest):
    listed = {p for p in manifest["files"] if p.startswith("source/")}
    found = {p.relative_to(ROOT).as_posix() for p in (ROOT / "source").rglob("*") if p.is_file()}
    require(listed == found, "source inventory")
    for name, info in manifest["files"].items():
        path = ROOT / name
        require(path.is_file() and not path.is_symlink(), name)
        require(path.stat().st_size == info["bytes"] and sha(path) == info["sha256"], name)
    for version, number in (("mmu6", "0.90.1.16"), ("wv1", "0.90.1.20")):
        folder = ROOT / "source" / version / "irq"
        xml = ElementTree.parse(folder / f"{DRIVER}.vcxproj")
        ns = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}
        expected = {"TargetName": DRIVER, "WindowsTargetPlatformVersion": "10.0.28000.0",
                    "PlatformToolset": "WindowsKernelModeDriver10.0", "DriverType": "KMDF",
                    "KMDF_VERSION_MAJOR": "1", "KMDF_VERSION_MINOR": "15", "SignMode": "Off"}
        for key, value in expected.items():
            require(xml.findtext(f".//m:{key}", namespaces=ns) == value, key)
        configs = xml.findall(".//m:ProjectConfiguration", ns)
        require([x.attrib["Include"] for x in configs] == ["Release|ARM64"], version)
        sources = {x.attrib["Include"] for x in xml.findall(".//m:ClCompile[@Include]", ns)}
        require(sources == {p.name for p in folder.glob("*.c")}, version)
        inf = (folder / f"{DRIVER}.inf").read_text(encoding="utf-8")
        require("," + number in inf and r"ACPI\N97G0004" in inf, version)
    print(f"PASS {len(manifest['files'])} files and two ARM64 project definitions")


def verify_acpi(path):
    """Compare the checked-in G76J resource template to the pinned driver contract."""
    asl = path.read_text(encoding="utf-8")
    parts = asl.split('Name (_HID, "N97G0004")')
    require(len(parts) == 2, "unique G76J HID")
    gpu = parts[1].split("Device (", 1)[0]
    require("Name (_CCA, Zero)" in gpu, "G76J cache coherency attribute")
    template = gpu.split("Name (_CRS, ResourceTemplate () {", 1)[-1].split("})", 1)[0]
    lines = ["".join(line.split()) for line in template.splitlines() if line.strip()]
    expected = [
        "Memory32Fixed(ReadOnly,0x15862000,0x1000)",
        "Memory32Fixed(ReadOnly,0x18402000,0x1000)",
        "Memory32Fixed(ReadWrite,0x18500000,0x1000)",
        "Memory32Fixed(ReadOnly,0x1A240000,0x3000)",
        "Memory32Fixed(ReadWrite,0x18502000,0x1000)",
        "Memory32Fixed(ReadWrite,0x18501000,0x1000)",
    ] + [f"Interrupt(ResourceConsumer,Level,ActiveHigh,Exclusive){{{n}}}" for n in (321, 319, 320)]
    require(lines == expected, "G76J _CRS order, access and interrupts")
    for version in ("mmu6", "wv1"):
        header = (ROOT / "source" / version / "irq/Probe.h").read_text(encoding="utf-8")
        normalized = re.sub(r"\s+", "", header).lower()
        for item in ("#defineg76_job_base0x18501000ull", "#defineg76_job_bytes0x1000u",
                     "#defineg76_page0x1000u", "#defineg76_gsi321u",
                     "g76gsi[g76_irqs]={g76_gsi,319u,320u}",
                     "g76pa[g76_windows]={0x15862000ull,0x18402000ull,0x18500000ull,"
                     "0x1a240000ull,0x18502000ull,g76_job_base}",
                     "g76len[g76_windows]={g76_page,g76_page,g76_page,3*g76_page,g76_page,g76_job_bytes}"):
            require(item in normalized, version + " " + item)
    print("PASS G76J ASL source contract, six memory windows and three interrupt lines")


def build_host(work, version, flags, units):
    src = ROOT / "source" / version
    exe = work / version
    cmd = [os.environ.get("CC", "clang"), "-std=c11", "-Wall", "-Wextra", "-Werror",
           *flags, "-I", work, "-I", src / "irq", *(src / unit for unit in units), "-o", exe]
    subprocess.run(cmd, cwd=work, check=True, timeout=120)
    return exe


def mmu6(work, flags, reference):
    # Compile the historical callback bodies against the in-memory KMDF stubs.
    src = ROOT / "source/mmu6"
    text = (src / "irq/N976nMaliIrq.c").read_text(encoding="utf-8")
    body = text[text.index("typedef struct {"):text.index("DRIVER_INITIALIZE DriverEntry;")]
    body += text[text.index("static int MapPage("):text.index("NTSTATUS MpEvtDeviceAdd(")]
    inc = work / "callbacks.inc"
    inc.write_bytes(body.encode())
    require(sha(inc) == reference["callbacks_sha256"], "MMU6 callback selection")
    for name in ("ntddk.h", "wdf.h"):
        (work / name).touch()
    exe = build_host(work, "mmu6", flags, ["tests/probe.c", "irq/Probe.c"])
    outputs = [work / f"sample{i}" for i in range(6)]
    result = subprocess.check_output([exe, *outputs], cwd=work, text=True, timeout=120).strip()
    require(result == reference["result"], result)
    require([sha(p) for p in outputs] == reference["sample_sha256"], "MMU6 synthetic records")
    print("MMU6", result)


def wv1(work, flags, reference):
    fixture = runpy.run_path(str(ROOT / "source/wv1/tests/legacy.py"))
    setup, before = fixture["build"]()
    after = fixture["simulate"](setup, before)
    require(fixture["inspect"](setup, after, True), "WV1 fixture walk")
    inputs = []
    for name, data in (("before", before), ("after", after)):
        path = work / name
        path.write_bytes(data)
        require(sha(path) == reference[name + "_sha256"], name)
        inputs.append(path)
    exe = build_host(work, "wv1", flags, ["tests/wv_test.c"])
    result = json.loads(subprocess.check_output([exe, *inputs], cwd=work, timeout=120))
    require(result == reference["result"], result)
    print("WV1 PASS", json.dumps(result, sort_keys=True))


def verify_image(path):
    """Check the linked ARM64 PE32+ and its section permissions, without loading it."""
    data = path.read_bytes()
    pe, = struct.unpack_from("<I", data, 60)
    machine, count = struct.unpack_from("<HH", data, pe + 4)
    opt_size, = struct.unpack_from("<H", data, pe + 20)
    opt = pe + 24
    require(data[:2] == b"MZ" and data[pe:pe+4] == b"PE\0\0" and machine == 0xAA64, path.name)
    require(count and opt_size >= 152 and struct.unpack_from("<H", data, opt)[0] == 0x20B,
            "PE32+ header")
    require(struct.unpack_from("<II", data, opt + 144) == (0, 0), "unsigned output")
    for i in range(count):
        flags, = struct.unpack_from("<I", data, opt + opt_size + 40*i + 36)
        require(flags & 0xA0000000 != 0xA0000000, f"writable executable section {i}")


def build_wdk(output, arch):
    require(sys.platform == "win32", "Windows WDK host required")
    msbuild, infverif = (shutil.which(x) for x in ("MSBuild.exe", "InfVerif.exe"))
    require(msbuild and infverif, "add MSBuild.exe and InfVerif.exe to PATH")
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    for variant in ("mmu6", "wv1"):
        dest = output / variant
        dest.mkdir()
        with TemporaryDirectory() as tmp:
            work = Path(tmp)
            for src in (ROOT / "source" / variant / "irq").iterdir():
                if src.suffix in (".c", ".h", ".vcxproj", ".inf"):
                    shutil.copyfile(src, work / src.name)
            project = DRIVER + ".vcxproj"
            subprocess.run([msbuild, project, "/nologo", "/v:minimal", "/t:Build",
                            "/p:Configuration=Release", "/p:Platform=ARM64",
                            "/p:SignMode=Off", "/p:EnableInf2cat=false",
                            "/p:PreferredToolArchitecture=" + arch,
                            "/p:OutDir=bin\\", "/p:IntDir=obj\\"], cwd=work, check=True)
            image = work / "bin" / (DRIVER + ".sys")
            verify_image(image)
            shutil.copyfile(image, work / image.name)
            subprocess.run([infverif, "/w", DRIVER + ".inf"], cwd=work, check=True)
            for ext in (".sys", ".pdb", ".map"):
                shutil.copyfile(image.with_suffix(ext), dest / (DRIVER + ext))
            print(variant, "ARM64 unsigned SYS SHA-256", sha(image))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--verify-only", action="store_true", help="hashes and project settings")
    mode.add_argument("--sanitize", action="store_true", help="run with ASan and UBSan")
    mode.add_argument("--wdk-out", type=Path, help="fresh output directory for unsigned builds")
    parser.add_argument("--host-arch", choices=("arm64", "x64"), default="arm64",
                        help="Windows build tools architecture, driver target stays ARM64")
    parser.add_argument("--acpi", type=Path, help="also check the G76J AcpiBspDsdt.asl source")
    args = parser.parse_args()
    manifest = json.loads((ROOT / "manifest.json").read_bytes())
    verify(manifest)
    if args.acpi:
        verify_acpi(args.acpi)
    if args.verify_only:
        return
    if args.wdk_out:
        build_wdk(args.wdk_out, args.host_arch)
        return
    require(sys.byteorder == "little" and struct.calcsize("P") == 8, "64-bit little-endian host")
    flags = ["-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if args.sanitize else ["-O2"]
    with TemporaryDirectory() as tmp:
        mmu6(Path(tmp), flags, manifest["host_reference"]["mmu6"])
        wv1(Path(tmp), flags, manifest["host_reference"]["wv1"])


if __name__ == "__main__":
    main()
