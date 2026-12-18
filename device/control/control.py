# SPDX-License-Identifier: MIT
"""Adapt a scratch copy of the public G76J package to CPUs 0 through 5."""
from hashlib import sha256
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[1] / "firmware/g76j/N976nPlatformPkg"
LIB = Path("Library/PlatformBootManagerLib")
DSDT = LIB / "AcpiBspDsdt"
ASL = "7bc47b57b6d09a2e1792bd1a45fd80fe89fcc3ac6bd516bbe4f9b3683f6113d7"
AML = "a4f2039e40fa360d03fdedec8fc86ce2f710451d5ccb3f1caa264ca8c3e9b076"

# iASL 20200925. Validate every patch site before emitting the C header.
SITES = {
    "BUTTON_NVS": (49489, "005b41b7"),
    "CPU1_DSDT_STA": (113, "dc"),
    "CPU2_DSDT_STA": (149, "dd"),
    "CPU3_DSDT_STA": (185, "de"),
    "BAT_DSDT_STA": (52035, "df"),
    "BAT_DSDT_LEASE": (52375, "00e0ad8b"),
    "TOUCH_DSDT_STA": (50121, "da"),
    "TOUCH_DSDT_ADDRESS": (50196, "00f0ad8b"),
    "UFS_DSDT_STA": (50285, "db"),
    "UFS_DSDT_LEASE": (50324, "00b0ad8b"),
    "UFS_DSDT_DMA": (50336, "00c0ad8b"),
    "UFS_DSDT_PAYLOAD": (50348, "0010ae8b"),
    "UFS_DSDT_TAIL": (50360, "0010b08b"),
    "A55_DSDT_STA": (51933, "d9"),
    "A55_DSDT_LEASE": (51971, "0090ad8b"),
    "TOUCH_GPIO_STA": (50005, "d8"),
    "TOUCH_IRQ_DIAGNOSTIC": (288, "e0"),
    "WIFI_ENABLE": (328, "d7"),
    "WIFI_DATA": (339, "90919293"),
    "WIFI_JOURNAL": (413, "55545756"),
}


def apply(pkg):
    """Change a fresh copy only. Never alter the reference source tree."""
    pkg = Path(pkg).resolve()
    if pkg == SOURCE or SOURCE in pkg.parents:
        raise ValueError("Use a scratch package copy")
    updates = {}

    def edit(name, *steps):
        path = pkg / name
        if path.resolve() != path or path.stat().st_nlink != 1:
            raise ValueError(f"Unsafe scratch file {name}")
        src = path.read_text()
        for step in steps:
            before, after = step[:2]
            if src.count(before) != 1:
                raise ValueError(f"Unexpected {name} source at {before}")
            if len(step) == 3:
                # Replace the span up to (but excluding) the end marker.
                start = src.index(before)
                src = src[:start] + step[2] + src[src.index(after, start):]
            else:
                src = src.replace(before, after)
        updates[path] = src

    edit("Include/N976nA55Probe.h", ("Ap[6]", "Ap[5]"))
    edit("Include/N976nAcpiPlatform.h",
         ("seven-core publication", "six-core publication"),
         ("GiccAp[6]", "GiccAp[5]"), ("Core[7]", "Core[6]"),
         ('196, "seven-core PPTT', '176, "six-core PPTT'))
    edit("Include/ResetMarkJournal.h", ("#define RM_ROLE 2U", "#define RM_ROLE 1U"))
    edit(LIB / "AcpiPlatform.c", ("seven admitted cores", "six admitted cores"),
         ("UID0..6 match", "UID0..5 match"))
    edit(LIB / "A55Entry.S",
         ("    /* The two M4 selectors", "    b.lo    .La55_park", "    cmp     x15, #1\n"),
         ("    b       .Lcheck_config", "    b.ne    .La55_park", ""),
         ("    cmp     x15, #0x100", "    tbz     x1, #24", ""),
         (".Lm4_identity:", ".Lcheck_part:", ""),
         ("selector 2, 3, 4, 5, 0x100 or 0x101", "selector 1 through 5"))
    order = ("{2, 3, 6, 7, 4, 5}", "{1, 2, 3, 4, 5}")
    edit(LIB / "A55Probe.c", order,
         ("  {2,     0x200,", "  {1,     0x100, 1, 0x4100d050, 0xff00fff0, TRUE},\n  {2,     0x200,"),
         ("  {0x100, 0x100,", "  {4,     0x400,", ""),
         (", including excluded CPU1", ", including both excluded M4 cores"),
         ("      case 0x531f0030:", "      default:", ""))
    edit(LIB / "PlatformBootManager.c", order,
         ("N976N M4 WIN7 ORDER", "N976N CONTROL 6C"), ("Current trial 7C", "Current trial 6C"))
    # No CPU6, GPU or diagnostic WMI device. There are no WMI witness
    # addresses to publish. The AP and mailbox admission checks stay active.
    edit(DSDT.with_suffix(".asl"),
         ("Device (CPU6)", "Name (TIRQ,", ""),
         ("Device (G76M)", "Device (BAT0)", ""))
    edit(LIB / "AcpiInstall.c",
         ("  CONST UINTN Offsets[] = { M4_WITNESS", "  mInstalledDsdt[9]=0;", ""),
         ("PROFILE_PHONE?7:1", "PROFILE_PHONE?6:1"))
    if sha256(updates[pkg / DSDT.with_suffix(".asl")].encode()).hexdigest() != ASL:
        raise ValueError("Control DSDT source mismatch")
    for path, src in updates.items():
        path.write_text(src)


def tables(stage, pkg):
    """Build the six-core AML and its private offset header in the scratch tree."""
    stage, pkg = Path(stage).resolve(), Path(pkg).resolve()
    prefix = stage / DSDT.name
    header = (pkg / DSDT).with_suffix(".h")
    if pkg.parent != stage or pkg == SOURCE or header.exists() or header.is_symlink():
        raise ValueError("Use a fresh scratch tree")
    subprocess.run(["iasl", "-we", "-p", prefix, (pkg / DSDT).with_suffix(".asl")],
                   cwd=stage, check=True)
    aml = prefix.with_suffix(".aml")
    data = aml.read_bytes()
    if (data[:4] != b"DSDT" or len(data) != int.from_bytes(data[4:8], "little")
            or sum(data) % 256 or sha256(data).hexdigest() != AML):
        raise ValueError("Unexpected six-core AML. Use ACPICA 20200925.")
    lines = ["#ifndef N976N_ACPI_BSP_DSDT_H_", "#define N976N_ACPI_BSP_DSDT_H_"]
    for name, (offset, value) in SITES.items():
        if not data.startswith(bytes.fromhex(value), offset):
            raise ValueError(f"Wrong DSDT sentinel for {name}")
        lines.append(f"#define N976N_{name}_OFFSET {offset}U")
    lines.append("STATIC CONST UINT8 mAcpiBspDsdt[] = {")
    lines.extend("  " + ",".join(f"0x{v:02X}" for v in data[i:i+12]) + ","
                 for i in range(0, len(data), 12))
    with header.open("x") as out:
        out.write("\n".join(lines + ["};", "#endif", ""]))
    print(f"CONTROL DSDT OK   {len(data)} bytes   {AML}", flush=True)
    return aml
