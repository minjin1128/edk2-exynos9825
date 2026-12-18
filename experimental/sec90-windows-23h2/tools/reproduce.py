#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Reproduce the seven-CPU G76J table fixture and compare the 23H2 observations."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from entry import verify_entry

HERE = Path(__file__).resolve().parent
SNAPSHOT = HERE.parent
ROOT = SNAPSHOT.parents[1]
LIB = Path("Library/PlatformBootManagerLib")
AFFINITY_MASK = 0xFF00FFFFFF


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def read(name):
    return json.loads((SNAPSHOT / "evidence" / name).read_text(encoding="utf-8"))


def extract(text, start, end):
    require(text.count(start) == 1, f"ambiguous source boundary {start}")
    a = text.index(start)
    return text[a:text.index(end, a)]


def generate(pkg, edk, cc):
    """Compile the unchanged table builder and selected production AP functions."""
    mde = edk / "MdePkg/Include"
    require((mde / "IndustryStandard/Acpi65.h").is_file(),
            "Initialize external/edk2 or pass --edk2 /path/to/edk2")
    text = (pkg / LIB / "A55Probe.c").read_text(encoding="utf-8")
    parts = [
        extract(text, "#define PAGE ", "STATIC BOOLEAN mAttempted;"),
        extract(text, "/* DT selectors,", "typedef struct {UINT64 El,"),
        extract(text, "STATIC BOOLEAN A55WitnessValid(", "STATIC EFI_STATUS A55Wait("),
        extract(text, "EFI_STATUS N976nA55PublishAcpi(", "/* Recheck exact reserved"),
    ]
    with TemporaryDirectory(prefix="n976n-7c-") as tmp:
        work = Path(tmp)
        (work / "publication.inc").write_text("\n".join(parts), encoding="utf-8")
        exe = work / "fixture"
        subprocess.run([
            cc, "-std=c11", "-O2", "-fshort-wchar", "-I", work, "-I", pkg / "Include",
            "-I", mde / "AArch64", "-I", mde, HERE / "topology.c",
            pkg / LIB / "AcpiPlatform.c", "-o", exe,
        ], cwd=work, check=True)
        return subprocess.check_output([exe], cwd=work, timeout=10)


def decode(blob, spec):
    madt, pptt = blob[:642], blob[642:]
    for name, data, sig in (("madt", madt, b"APIC"), ("pptt", pptt, b"PPTT")):
        require(data[:4] == sig and int.from_bytes(data[4:8], "little") ==
                len(data) == spec[name + "_bytes"], f"{name} length or signature")
        require(sum(data) % 256 == 0, f"{name} checksum")
        require(sha256(data).hexdigest() == spec[name + "_sha256"], f"{name} digest")

    rows = []
    for i in range(7):
        pos = 44 + 82 * i
        require(madt[pos:pos+2] == bytes((11, 82)), "GICC type or size")
        iface, uid, flags, ver = struct.unpack_from("<IIII", madt, pos + 4)
        parked, = struct.unpack_from("<Q", madt, pos + 24)
        mpidr, efficiency = struct.unpack_from("<QB", madt, pos + 68)
        rows.append(dict(uid=uid, interface=iface, flags=flags, parking_version=ver,
                         parked_address=parked, mpidr=mpidr, efficiency=efficiency))
        leaf = struct.unpack_from("<BBHIIII", pptt, 56 + 20 * i)
        require(leaf == (0, 20, 0, 10, 36, uid, 0), "PPTT parent or UID mismatch")
    require(rows == spec["gicc"], "GICC output differs from the G76J fixture")
    return rows


def check_asl(asl, gpu):
    nodes = re.findall(r"Device \(CPU(\d+)\)\s*\{\s*Name \(_HID, \"ACPI0007\"\)"
                       r"\s*Name \(_UID, (Zero|\d+)\)", asl)
    require(nodes == [(str(i), str(i) if i else "Zero") for i in range(7)], "CPU namespace")
    body = extract(asl, "Device (G76M)", "Device (BAT0)")
    for token in ('Name (_HID, "N97G0004")', 'Name (_UID, Zero)', 'Name (_CCA, Zero)',
                  r'If (\_SB.CPU3._STA == 0x0F)'):
        require(token in body, f"G76M missing {token}")
    mem = re.findall(r"Memory32Fixed \((\w+), (0x\w+), (0x\w+)\)", body)
    access = {"ReadOnly": "read-only", "ReadWrite": "read-write"}
    windows = [dict(access=access[a], address=addr.lower(), length=int(size, 16))
               for a, addr, size in mem]
    irq = re.findall(r"Interrupt \(ResourceConsumer, Level, ActiveHigh, Exclusive\) "
                     r"\{ (\d+) \}", body)
    require(windows == gpu["windows"] and list(map(int, irq)) == gpu["gsi"],
            "G76J resource order")


def compare(rows, windows, clocks):
    by_affinity = {r["mpidr"]: r for r in rows}
    require(len(by_affinity) == 7, "duplicate GICC affinity")
    models = {0xD05: "A55", 0xD0A: "A75", 0x003: "M4"}
    predicted = windows["kd1_three_class_prediction_by_interface"]
    fields = windows["model_fields"]
    require(len(fields) == len(set(fields)) == 6, "class field count")
    for phase in ("kd1", "hetero2"):
        seen = set()
        require(sorted(x["lp"] for x in windows[phase]) == list(range(7)), "LP count")
        for cpu in windows[phase]:
            gicc = by_affinity[int(cpu["mpaffinity"], 16) & AFFINITY_MASK]
            iface, domain = gicc["interface"], models[int(cpu["model"], 16)]
            require(iface not in seen and (iface, gicc["uid"], domain) ==
                    (cpu["physical_if"], cpu["uid"], cpu["domain"]), f"{phase} identity")
            seen.add(iface)
            if phase == "kd1":
                require(cpu["hal_class"] == 0 and cpu["performance"] == int(domain != "M4"),
                        "KD1 baseline")
            else:
                require(cpu["hal_class"] == gicc["efficiency"], "HAL class")
                require([cpu[key] for key in fields] == predicted[str(iface)],
                        f"prediction mismatch for interface {iface}")

    rates = {}
    for domain, pll in clocks["domains"].items():
        word = int(pll["con0"], 16)
        require(word & 0xA0000090 == 0xA0000010, f"{domain} PLL state")
        m, p, s = word >> 16 & 1023, word >> 8 & 63, word & 7
        require(m and p and pll["reference_hz"] == 26000000, f"{domain} PLL parameters")
        require(26000000 * m == pll["pll_hz"] * (p << s), f"{domain} PLL arithmetic")
        rates[domain] = pll["pll_hz"]
    expected = {r["physical_if"]: r["domain"] for r in windows["hetero2"]}
    require(sorted(x["physical_if"] for x in clocks["processors"]) == sorted(expected),
            "missing or duplicate processor in clock sample")
    for cpu in clocks["processors"]:
        iface = by_affinity[int(cpu["affinity"], 16) & AFFINITY_MASK]["interface"]
        require(iface == cpu["physical_if"] and cpu["domain"] == expected[iface],
                "clock sample identity")
        require(cpu["prcb_mhz"] * 1000000 == rates[cpu["domain"]], "PRCB MHz")
    return rates


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--platform", type=Path, default=ROOT / "firmware/g76j/N976nPlatformPkg")
    args.add_argument("--edk2", type=Path, default=ROOT / "external/edk2")
    args.add_argument("--cc", default="cc", help="C compiler name or absolute path")
    args.add_argument("--clang", help="also cross-assemble AP entry with this Clang executable")
    args.add_argument("--out", type=Path, help="new output directory for host fixture tables")
    opt = args.parse_args()
    pkg = opt.platform.resolve()
    spec = read("g76j.json")
    for name, digest in spec["inputs_sha256"].items():
        require(sha256((pkg / name).read_bytes()).hexdigest() == digest, f"source drift: {name}")
    check_asl((pkg / LIB / "AcpiBspDsdt.asl").read_text(encoding="utf-8"), spec["gpu"])
    print("G76J source and ASL match. 7 CPU nodes, 6 GPU windows, 3 interrupts.")
    if opt.clang:
        verify_entry(pkg, opt.clang, spec["ap_entry"])
        print("AP entry matches. 848 bytes, config at 792, no text relocations.")
    blob = generate(pkg, opt.edk2.resolve(), opt.cc)
    rows = decode(blob, spec["table_wire"])
    print("C fixture passed. 5 rejection cases, MADT 642 bytes, PPTT 196 bytes.")
    rates = compare(rows, read("windows.json"), read("clocks.json"))
    print("GIC interfaces:", " ".join(str(r["interface"]) for r in rows))
    print("HAL 7/7, predicted class fields 42/42. PLL outputs (MHz):",
          ", ".join(f"{k} {v // 1000000}" for k, v in rates.items()))
    if opt.out:
        opt.out.mkdir()
        for name, data in (("madt.bin", blob[:642]), ("pptt.bin", blob[642:])):
            with (opt.out / name).open("xb") as stream:
                stream.write(data)


if __name__ == "__main__":
    main()
