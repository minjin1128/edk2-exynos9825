"""Resolve the first N976N M4 CPU_ON target from its saved runtime DTB."""

import argparse
import json
import sys
from pathlib import Path

REFERENCES = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REFERENCES / "sec90-a75-smp1"))
from check_selector import BASELINE, cells, inspect as inspect_a75, read_tree, require


CPU6_SELECTOR = 0x100
M4_GROUP = "/cpus/cpu-map/cluster1/coregroup0"


def inspect(dtb, selector=CPU6_SELECTOR):
    require(selector == CPU6_SELECTOR, "only the first M4 selector 0x100 is supported")
    # This checks the PSCI SMC function, address width, distinct selectors,
    # CPU phandles, complete CPU map and the established A75 topology.
    baseline = inspect_a75(dtb, 4)
    bootargs = read_tree(dtb, ["-ts"], "/chosen", "bootargs").split()
    for key, value in (("androidboot.em.model", "SM-N976N"), ("androidboot.hardware", "exynos9825")):
        matches = [arg for arg in bootargs if arg.startswith(key + "=")]
        require(matches == [f"{key}={value}"], f"missing or conflicting {key} for N976N")

    for position, target in enumerate((CPU6_SELECTOR, 0x101)):
        node = f"/cpus/cpu@{target:04x}"
        core = f"{M4_GROUP}/core{position}"
        handle = cells(dtb, node, "phandle")
        require(cells(dtb, node, "reg") == (0, target) and cells(dtb, core, "cpu") == handle,
                f"{core}: wrong M4 CPU map position")
        compatible = read_tree(dtb, ["-ts"], node, "compatible").split()
        require(compatible == ["arm,cheetah", "arm,armv8"], f"{node}: expected Cheetah")
    cpu = "/cpus/cpu@0100"
    require(read_tree(dtb, ["-ts"], cpu, "enable-method") == "psci", f"{cpu}: expected PSCI")
    status = read_tree(dtb, ["-ts", "-d", "okay"], cpu, "status")
    require(status in ("ok", "okay"), f"{cpu}: CPU unavailable")
    return {
        "device_model": "SM-N976N",
        "dt_model": baseline["model"],
        "dtb_sha256": baseline["dtb_sha256"],
        "psci_method": baseline["psci_method"],
        "cpu_on_function": baseline["cpu_on_function"],
        "cpu_map_node": f"{M4_GROUP}/core0",
        "cpu_node": cpu,
        "phandle": cells(dtb, cpu, "phandle")[0],
        "cpu_on_selector": selector,
        "target_entry_observed": False,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dtb", type=Path, nargs="?", default=BASELINE)
    parser.add_argument("--selector", type=lambda value: int(value, 0), default=CPU6_SELECTOR)
    args = parser.parse_args()
    try:
        print(json.dumps(inspect(args.dtb, args.selector), indent=2))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
