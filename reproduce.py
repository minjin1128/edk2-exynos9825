#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run the Phase 1 public checks without a phone, VM image or Windows media."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
PLATFORM = "firmware/g76j"
ASL = PLATFORM + "/N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl"
CPU = "experimental/sec90-windows-23h2/tools"
GPU = "experimental/sec90-mali-g76/check.py"
WIFI = "experimental/sec90-peripherals/check.py"
UFS = "experimental/sec90-storage/tools/reproduce.py"


def run(*args):
    print("\n+", " ".join(args), flush=True)
    subprocess.run([sys.executable, "-B", *args], cwd=ROOT, check=True)


def sources():
    manifest = json.loads((ROOT / "config/phase1.json").read_text())
    for name, expected in manifest["files"].items():
        path = ROOT / name
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise SystemExit(f"Source missing or changed: {name}")
    print(f"SHA-256 OK for {len(manifest['files'])} pinned research inputs.", flush=True)
    return manifest["edk2"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--quick", action="store_true", help="Python-only integrity and fixture checks")
    mode.add_argument("--firmware", action="store_true", help="also link media-free G76J on Linux")
    parser.add_argument("--sanitize", action="store_true", help="ASan and UBSan on storage, Wi-Fi and GPU models")
    args = parser.parse_args()
    if args.quick and args.sanitize:
        parser.error("sanitizers require the compiled host tests")
    if not __debug__:
        parser.error("run without -O or PYTHONOPTIMIZE")
    revision = sources()
    run("-m", "unittest", "discover", "-s", "tests")
    run(CPU + "/test_reproduce.py")
    run(GPU, "--verify-only", "--acpi", ASL)
    if not args.quick:
        for program in ("git", "clang", "clang++"):
            if not shutil.which(program):
                raise SystemExit(f"Missing {program}. See docs/REPRODUCE.md")
        repo = ROOT / "external/edk2"
        if not (repo / ".git").exists():
            raise SystemExit("Run git submodule update --init external/edk2 first.")
        if subprocess.check_output(["git", "-C", repo, "rev-parse", "HEAD"], text=True).strip() != revision:
            raise SystemExit(f"Expected EDK II {revision}")
        subprocess.run(["git", "-C", repo, "diff", "--quiet", "HEAD", "--", "MdePkg/Include"], check=True)
        os.environ["CC"] = "clang"
        extra = ["--sanitize"] if args.sanitize else []
        run(CPU + "/reproduce.py", "--cc", "clang", "--clang", "clang")
        run(UFS, "--cc", "clang", *extra)
        run(WIFI, *extra)
        run(GPU, *extra)
        if args.firmware:
            run(PLATFORM + "/build.py")
    print("\nPASS   Public research checks only. No hardware was used.")


if __name__ == "__main__":
    main()
