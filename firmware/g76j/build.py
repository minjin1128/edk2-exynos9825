#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rebuild the Phase 1 G76J AArch64 platform in an isolated, media-free tree."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from link import link

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PKG = "N976nPlatformPkg"
DSDT = Path("Library/PlatformBootManagerLib/AcpiBspDsdt")
EDK = "870158586f14dbf9d57e312ea6ea87141a1b0699"
AML = "2dc4868e2ecaf4f673a7fdba6d1cb37579a99a90bb040d9e866582534da4f8e9"
PACKAGES = ("BaseTools MdePkg MdeModulePkg ArmPkg ArmPlatformPkg EmbeddedPkg "
            "UefiCpuPkg SecurityPkg FatPkg CryptoPkg edksetup.sh License.txt").split()
BROTLI = "BaseTools/Source/C/BrotliCompress/brotli"
FDT = "MdePkg/Library/BaseFdtLib/libfdt"
MIPI = "MdePkg/Library/MipiSysTLib/mipisyst"


def check(ok, message):
    if not ok:
        raise SystemExit(message)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def export(repo, revision, dest, paths):
    # Export exactly the pinned tree. Discard local build products and overlays.
    dest.mkdir(parents=True, exist_ok=True)
    with subprocess.Popen(["git", "-C", repo, "archive", revision, "--", *paths],
                          stdout=subprocess.PIPE) as proc:
        subprocess.run(["tar", "-xf", "-", "-C", dest], stdin=proc.stdout, check=True)
        check(proc.wait() == 0, f"Cannot export {repo} at {revision}")


def upstream(dest):
    repo = ROOT / "external/edk2"
    check((repo / ".git").exists(), "Initialize external/edk2 first (see firmware/g76j/README.md)")
    export(repo, EDK, dest, PACKAGES)
    for name in (BROTLI, MIPI, FDT):
        revision = subprocess.check_output(
            ["git", "-C", repo, "rev-parse", f"{EDK}:{name}"], text=True).strip()
        check((repo / name / ".git").exists(), f"Initialize EDK2 submodule {name}")
        export(repo / name, revision, dest / name, [])
    shutil.copytree(dest / BROTLI / "c",
                    dest / "MdeModulePkg/Library/BrotliCustomDecompressLib/brotli/c")
    subprocess.run([sys.executable, ROOT / "patches/code_allocation_nx.py", dest], check=True)


def tables(stage, pkg):
    prefix = stage / "AcpiBspDsdt"
    subprocess.run(["iasl", "-we", "-p", prefix, (pkg / DSDT).with_suffix(".asl")],
                   cwd=stage, check=True)
    aml = prefix.with_suffix(".aml")
    data = aml.read_bytes()
    check(data[:4] == b"DSDT" and int.from_bytes(data[4:8], "little") == len(data)
          and sum(data) % 256 == 0 and sha(aml) == AML,
          "Unexpected AML. G76J patch offsets require iASL 20200925 and the exact ASL.")
    lines = [(HERE / "offsets.h").read_text().rstrip(),
             "STATIC CONST UINT8 mAcpiBspDsdt[] = {"]
    lines.extend("  " + ",".join(f"0x{v:02X}" for v in data[i:i+12]) + ","
                 for i in range(0, len(data), 12))
    (pkg / DSDT).with_suffix(".h").write_text("\n".join(lines + ["};", "#endif", ""]))
    print(f"DSDT OK   {len(data)} bytes   {AML}", flush=True)
    return aml


def without_media(pkg):
    # A zero serial is explicitly rejected by UserdataVolume.inc. Neither
    # Windows boot files nor an actual volume identifier enter this build.
    (pkg / "Include/UserdataNtfsManifest.h").write_text(
        "#define N976N_USERDATA_NTFS_SERIAL 0ULL\n"
        "#define N976N_USERDATA_NTFS_TOTAL_SECTORS 0xffffffULL\n"
        "STATIC CONST UINT8 mN976nUserdataBootSha256[32] = {0};\n"
        "STATIC CONST UINT8 mN976nUserdataBpb[77] = {0};\n")
    fdf = pkg / "N976nPlatformPkg.fdf"
    source = fdf.read_text()
    start = source.index("  # Unchanged Microsoft binary")
    end = source.index("[Rule.Common.DXE_CORE]", start)
    check(source[start:end].count("  FILE ") == 2
          and source[start:end].count("/BootMedia/") == 2, "Unexpected FDF layout")
    fdf.write_text(source[:start] + source[end:])


def build(stage, jobs):
    edk = stage / "edk2"
    upstream(edk)
    (stage / "tmp").mkdir()
    (edk / "Conf").mkdir()
    env = dict(os.environ, PYTHON_COMMAND="python3", CLANG_BIN="/usr/bin/",
               CLANGPDB_DLL="/usr/bin/", WORKSPACE=str(edk), PACKAGES_PATH=f"{edk}:{stage}",
               TMPDIR=str(stage / "tmp"), SOURCE_DATE_EPOCH="1795244299",
               PYTHONHASHSEED="0", LC_ALL="C", JOBS=str(jobs))
    subprocess.run(["bash", "-ec", """
        source edksetup.sh BaseTools
        make -C BaseTools/Source/C -j"$JOBS"
        build -a AARCH64 -t CLANGPDB -b DEBUG -n "$JOBS" \
          -p N976nPlatformPkg/N976nPlatformPkg.dsc \
          -D N976N_QEMU=0 -D N976N_UFS_QUERY_EXPERIMENT=13 -D N976N_GOP_Y_INSET=0
    """], cwd=edk, env=env, check=True)
    tree = edk / "Build/N976nPlatform/DEBUG_CLANGPDB"
    fv = tree / "FV/DXE.Fv"
    check(fv.read_bytes()[40:44] == b"_FVH", "Missing firmware volume signature")
    files = [fv]
    for name in ("N976nPhoneSec", "BdsDxe", "DxeCore", "N976nBootMediaDxe", "ResetSystemRuntimeDxe"):
        file = tree / "AARCH64" / (name + ".efi")
        data = file.read_bytes()
        offset = struct.unpack_from("<I", data, 60)[0]
        check(data[:2] == b"MZ" and data[offset:offset+6] == b"PE\0\0\x64\xaa",
              f"{name} is not an ARM64 PE image")
        files.append(file)
    files.append(link(stage, files[1], fv))
    return files


@contextmanager
def workspace(reference):
    if reference:
        # Debug strings contain this absolute path. Never reuse an existing tree.
        path = Path("/dev/shm/n976n-g76j-phase1")
        path.mkdir(mode=0o700)
        try:
            yield path
        finally:
            shutil.rmtree(path)
    else:
        with tempfile.TemporaryDirectory(prefix="g76j-") as tmp:
            yield Path(tmp)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tables-only", action="store_true", help="only regenerate and verify the DSDT")
    parser.add_argument("--output", type=Path, help="save research outputs in a new directory")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    parser.add_argument("--reference", action="store_true", help="use a fixed fresh path under /dev/shm")
    args = parser.parse_args()
    check(__debug__, "Run without Python optimization")
    check(1 <= args.jobs <= 64, "Choose 1 to 64 jobs")
    check(not args.output or not args.output.exists(), "Choose a new output directory")
    check(shutil.which("iasl"), "Install acpica-tools (iASL 20200925)")
    with workspace(args.reference) as tmp:
        stage = tmp.resolve()
        check(not any(c.isspace() or c == ":" for c in str(stage)), "Choose a simple TMPDIR")
        pkg = stage / PKG
        shutil.copytree(HERE / PKG, pkg)
        files = [tables(stage, pkg)]
        if not args.tables_only:
            without_media(pkg)
            files.extend(build(stage, args.jobs))
        result = {"profile": "tables" if args.tables_only else "G76J media-free",
                  "flashable": False, "hardware_test": False,
                  "sha256": {f.name: sha(f) for f in files}}
        report = json.dumps(result, indent=2) + "\n"
        if args.output:
            args.output.mkdir(parents=True)
            for f in files:
                shutil.copyfile(f, args.output / f.name)
            (args.output / "report.json").write_text(report)
        print(report)


if __name__ == "__main__":
    main()
