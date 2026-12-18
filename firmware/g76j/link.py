# SPDX-License-Identifier: MIT
"""Compile the G76J entry against the freshly built SEC and FV. Export ELF only."""
from pathlib import Path
import struct
import subprocess
import sys
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from elf import extract_elf
from pe import prepare_pe


def link(stage, sec_path, fv_path):
    payload, pe = prepare_pe(sec_path.read_bytes())
    fv = fv_path.read_bytes()
    if len(fv) != 0x9ab000:
        raise ValueError("G76J FV size changed")
    writable = " || ".join(
        f"(rva >= {b} && rva <= {e} && size <= {e}-rva)" for b, e in pe["writable_ranges"])
    addresses = " || ".join(
        f'(rva >= {s["rva"]} && rva < {s["rva"]+s["virtual_size"]})' for s in pe["sections"])
    (stage / "sec_payload_config.h").write_text(f"""#define SEC_PE_SIZE {len(payload)}
#define SEC_PE_ENTRY {pe["entry_rva"]}
#define SEC_PE_FIXUP_COUNT {len(pe["fixups"])}
#define SEC_PE_IMAGEBASE_OFFSET {struct.unpack_from("<I", payload, 60)[0]+48}
#define SEC_FV_SIZE {len(fv)}
#define SEC_PE_CRC {zlib.crc32(payload)}U
#define SEC_FV_CRC {zlib.crc32(fv)}U
static int sec_pe_writable(uint64_t rva,uint64_t size) {{ return {writable}; }}
static int sec_pe_address(uint64_t rva) {{ return {addresses}; }}
""")
    (stage / "sec.mapped").write_bytes(payload)
    (stage / "DXE.Fv").write_bytes(fv)
    blocks = [("sec_payload", "secimage", '.incbin "sec.mapped"', 4096),
              ("sec_fixups", "rodata.fixups", "\n".join(f".long {n}" for n in pe["fixups"]), 4),
              ("dxe_fv", "bootpayload", '.incbin "DXE.Fv"', 4096)]
    (stage / "payload.S").write_text("".join(f""".section .{section},"a"
.balign {align}
.global {name}_begin,{name}_end
.type {name}_begin,%object
.type {name}_end,%object
{name}_begin:
{body}
{name}_end:
""" for name, section, body, align in blocks))
    flags = ["clang", "--target=aarch64-none-elf", "-march=armv8-a", "-I", stage,
             "-I", stage / "N976nPlatformPkg/Include"]
    cflags = ("-std=c11 -O1 -ffreestanding -fno-builtin -fno-common -fno-stack-protector "
              "-fno-unwind-tables -fno-asynchronous-unwind-tables -fno-omit-frame-pointer "
              "-fno-optimize-sibling-calls -mgeneral-regs-only -mstrict-align -ffixed-x18 "
              "-fpie -fvisibility=hidden -Wall -Wextra -Werror").split()
    for source in (HERE / "entry/start.S", HERE / "entry/loader.c", stage / "payload.S"):
        extra = cflags if source.suffix == ".c" else []
        subprocess.run([*flags, *extra, "-c", source, "-o", source.stem + ".o"],
                       check=True, cwd=stage)
    elf = stage / "g76j-research.elf"
    subprocess.run(["ld.lld", "-m", "aarch64elf", "--static", "--no-undefined", "--no-relax",
                    "--emit-relocs", "--build-id=none", "-T", ROOT / "entry/sec68.ld",
                    "-o", elf, "start.o", "loader.o", "payload.o"], check=True, cwd=stage)
    image, symbols, _ = extract_elf(elf.read_bytes())
    for name, data in [("sec_payload", payload), ("dxe_fv", fv)]:
        if image[symbols[name+"_begin"]:symbols[name+"_end"]] != data:
            raise ValueError(f"{name} changed during linking")
    return elf
