"""Check the N976N CPU_ON selector using only the CPU and PSCI nodes of a saved DTB."""

import argparse
import hashlib
import json
import os
import subprocess
from pathlib import Path


BASELINE = Path(__file__).resolve().parents[1] / "sec89-charge1/twrp-20261105-02/runtime.dtb"
CPU_MAP = "/cpus/cpu-map"
MID_GROUP = f"{CPU_MAP}/cluster0/coregroup1"


def read_tree(dtb, options, *location):
    command = ["fdtget", *options, str(dtb), *location]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode:
        raise ValueError(f"{' '.join(location)}: {result.stderr.strip()}")
    return result.stdout.strip()


def cells(dtb, path, prop):
    return tuple(int(n, 16) for n in read_tree(dtb, ["-tx"], path, prop).split())


def require(condition, message):
    if not condition:
        raise ValueError(message)


def inspect(dtb, selector):
    require(selector in (4, 5), "requested selector is outside the two Prometheus CPUs")
    model = read_tree(dtb, ["-ts"], "/", "model")
    compat = read_tree(dtb, ["-ts"], "/", "compatible").split()
    require("D2X" in model.split() and "samsung,exynos9825" in compat,
            "expected a D2X Exynos9825 device tree")
    require(read_tree(dtb, ["-ts"], "/psci", "compatible") == "arm,psci" and
            read_tree(dtb, ["-ts"], "/psci", "method") == "smc" and
            cells(dtb, "/psci", "cpu_on") == (0xC4000003,), "unexpected PSCI CPU_ON")
    require(cells(dtb, "/cpus", "#address-cells") == (2,) and
            cells(dtb, "/cpus", "#size-cells") == (0,), "unexpected CPU address encoding")

    cpu_by_handle = {}
    selectors = set()
    for name in read_tree(dtb, ["-l"], "/cpus").splitlines():
        if not name.startswith("cpu@"):
            continue
        path = f"/cpus/{name}"
        require(read_tree(dtb, ["-ts"], path, "device_type") == "cpu", f"{path}: invalid device type")
        register = cells(dtb, path, "reg")
        require(len(register) == 2 and register[0] == 0, f"{path}: invalid selector width")
        cpu = register[1]
        require(cpu == int(name.split("@")[1], 16) and cpu not in selectors,
                f"{path}: duplicate or conflicting selector")
        selectors.add(cpu)
        handle = cells(dtb, path, "phandle")
        require(len(handle) == 1 and handle[0] not in (0, 0xFFFFFFFF)
                and handle[0] not in cpu_by_handle, f"{path}: invalid or duplicate CPU phandle")
        props = read_tree(dtb, ["-p"], path).splitlines()
        if "linux,phandle" in props:
            require(cells(dtb, path, "linux,phandle") == handle, f"{path}: phandles disagree")
        cpu_by_handle[handle[0]] = (cpu, path)
    require(selectors == {0, 1, 2, 3, 4, 5, 0x100, 0x101}, "expected eight distinct D2X selectors")

    mapped = {}
    pending = [CPU_MAP]
    while pending:
        path = pending.pop()
        children = read_tree(dtb, ["-l"], path).splitlines()
        if children:
            require("cpu" not in read_tree(dtb, ["-p"], path).splitlines(), f"{path}: ambiguous CPU map")
            pending.extend(f"{path}/{child}" for child in children)
            continue
        ref = cells(dtb, path, "cpu")
        require(len(ref) == 1 and ref[0] in cpu_by_handle, f"{path}: missing or unknown CPU phandle")
        cpu, cpu_path = cpu_by_handle[ref[0]]
        require(cpu not in mapped, f"{path}: duplicate CPU map reference")
        mapped[cpu] = (path, cpu_path, ref[0])
    require(mapped.keys() == selectors, "incomplete CPU map")

    for cpu in (4, 5):
        core, cpu_path, _ = mapped[cpu]
        require(core == f"{MID_GROUP}/core{cpu - 4}", f"{cpu_path}: unexpected CPU map position")
        require(read_tree(dtb, ["-ts"], cpu_path, "compatible").split() == ["arm,prometheus", "arm,armv8"],
                f"{cpu_path}: expected Prometheus compatibility")
        require(read_tree(dtb, ["-ts"], cpu_path, "enable-method") == "psci", f"{cpu_path}: invalid enable-method")
        status = read_tree(dtb, ["-ts", "-d", "okay"], cpu_path, "status")
        require(status in ("ok", "okay"), f"{cpu_path}: CPU unavailable")

    # Also reject malformed trees and phandle collisions outside /cpus.
    result = subprocess.run(["dtc", "-q", "-I", "dtb", "-O", "dtb", "-o",
                             os.devnull, str(dtb)], capture_output=True)
    require(result.returncode == 0, "device tree consistency check failed")

    core, path, handle = mapped[selector]
    return {"model": model, "dtb_sha256": hashlib.sha256(dtb.read_bytes()).hexdigest(),
            "cpu_map_node": core, "phandle": handle, "cpu_node": path,
            "cpu_on_selector": selector, "psci_method": "smc", "cpu_on_function": "0xc4000003",
            "uefi_entry_observed": False, "uefi_mpidr_el1": None, "uefi_midr_el1": None,
            "gic_cpu_interface_id": None, "windows_processor_publication_observed": False}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dtb", type=Path, nargs="?", default=BASELINE)
    parser.add_argument("--selector", type=lambda n: int(n, 0), default=4)
    args = parser.parse_args()
    try:
        print(json.dumps(inspect(args.dtb, args.selector), indent=2))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
