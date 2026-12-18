#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the six-processor profile in a temporary, media-free tree."""
import argparse
from pathlib import Path
import shutil
import sys
import tempfile

import control as c


def check(link):
    with tempfile.TemporaryDirectory(prefix="control-") as temp:
        stage = Path(temp).resolve()
        pkg = stage / c.SOURCE.name
        shutil.copytree(c.SOURCE, pkg)
        c.apply(pkg)
        try:
            c.apply(pkg)
        except ValueError:
            pass
        else:
            raise ValueError("A second application must fail")
        table = c.tables(stage, pkg)
        asl = (pkg / c.DSDT).with_suffix(".asl").read_text()
        probe = (pkg / c.LIB / "A55Probe.c").read_text()
        if (asl.count("Device (CPU") != 6 or "NNUF0078" not in asl
                or "N97G0004" in asl or "{1, 2, 3, 4, 5}" not in probe
                or "0x531f0030" in probe):
            raise ValueError("Control processor or device set mismatch")
        if link:
            sys.path.insert(0, str(c.SOURCE.parent))
            import build
            build.without_media(pkg)
            files = build.build(stage, 6)
            # The zero-serial fixture intentionally cannot reach Windows.
            # Keep the on-media single-copy check in media.py.
            copies = files[0].read_bytes().count(table.read_bytes())
            print(f"Media-free PE, FV and ELF linked. Exact DSDT copies in FV: {copies}")
            print("No media binding or on-device validation.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--link", action="store_true", help="also build with CLANGPDB")
    check(parser.parse_args().link)
