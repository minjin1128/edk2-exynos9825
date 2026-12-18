#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check both Wi-Fi source sets and run the synthetic receive and RAM tests."""
import argparse
import hashlib
import json
from pathlib import Path
from statistics import median
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent


def check_measurements(manifest):
    data = (ROOT / "measurements.json").read_bytes()
    if hashlib.sha256(data).hexdigest() != manifest["measurements_sha256"]:
        raise SystemExit("Measurement file mismatch")
    records = json.loads(data)
    wifi = records["wifi_fix24"]
    total = wifi["table_elapsed_us"]
    elapsed = wifi["elapsed_ms"] * 1000
    trials = records["ufs_payloadnc1"]["trials"]
    print(f"FIX24: {total / wifi['table_checks'] / 1000:.3f} ms/check, "
          f"{total / elapsed:.2%} of elapsed time, "
          f"{total / wifi['worker_active_elapsed_us']:.2%} of worker-active time")
    print(f"PAYLOADNC1: {median(x['read_MB_s'] for x in trials):.2f} MB/s, "
          f"{median(x['mean_copy_us'] for x in trials):.2f} us copy, "
          f"{median(x['mean_guard_us'] for x in trials):.2f} us guards")
    for x in records["ufs_io128"]["results"]:
        print(f"IO128 {x['row']}: {x['read_MB_s']:.2f} MB/s read, "
              f"{x['write_MB_s']:.2f} MB/s write")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="clang", help="C11 compiler executable")
    parser.add_argument("--cxx", default="clang++", help="C++17 compiler executable")
    parser.add_argument("--sanitize", action="store_true", help="also run ASan and UBSan")
    args = parser.parse_args()
    manifest = json.loads((ROOT / "manifest.json").read_text(encoding="utf-8"))
    for name, entry in manifest["files"].items():
        content = (ROOT / name).read_bytes()
        if hashlib.sha256(content).hexdigest() != entry["sha256"] or len(content) != entry["bytes"]:
            raise SystemExit(f"Source mismatch: {name}")
    check_measurements(manifest)
    print("PASS source and measurement identities", flush=True)
    flags = ["-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror", "-pthread"]
    modes = {"optimized": ["-O2"]}
    if args.sanitize:
        modes["asan+ubsan"] = ["-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    source = ROOT / "wifi-table"
    tests = [
        ("receive", args.cxx, "-std=c++17", [ROOT / "wifi-receive/test.cpp"],
         manifest["expected_receive_output"]),
        ("table", args.cc, "-std=c11", [source / "table.c", source / "PrivateTable.c"],
         manifest["expected_output"]),
    ]
    with tempfile.TemporaryDirectory(prefix="n976n-table-") as work:
        for mode, extra in modes.items():
            for name, compiler, standard, inputs, expected in tests:
                binary = Path(work).resolve() / f"{name}-{mode}"
                subprocess.run([compiler, standard, *flags, *extra, *inputs, "-o", binary],
                               cwd=work, check=True, timeout=60)
                result = subprocess.run([binary], cwd=work, check=True, stdout=subprocess.PIPE,
                                        text=True, timeout=30)
                if result.stdout.strip() != expected:
                    raise SystemExit(f"Unexpected {name} {mode} output: {result.stdout!r}")
                print(name, mode, result.stdout.strip())


if __name__ == "__main__":
    main()
