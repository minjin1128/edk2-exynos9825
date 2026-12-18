# SPDX-License-Identifier: MIT
"""Assemble the original AP entry stub without running it. No linker or objcopy."""

import hashlib
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory


def verify_entry(pkg, clang, expected):
    with TemporaryDirectory(prefix="n976n-ap-") as tmp:
        obj = Path(tmp) / "entry.o"
        subprocess.run([clang, "--target=aarch64-none-elf", "-I", pkg / "Include",
                        "-c", pkg / "Library/PlatformBootManagerLib/A55Entry.S",
                        "-o", obj], check=True)
        data = obj.read_bytes()

    # ELF64 little-endian, ET_REL, EM_AARCH64. Only inspect the object just built.
    if (data[:7] != b"\x7fELF\x02\x01\x01" or
            struct.unpack_from("<HH", data, 16) != (1, 183)):
        raise ValueError("expected an AArch64 ELF object")
    offset, = struct.unpack_from("<Q", data, 40)
    stride, count, names = struct.unpack_from("<HHH", data, 58)
    if stride != 64 or names >= count:
        raise ValueError("bad ELF section index")
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, offset + i * stride)
                for i in range(count)]

    def body(section):
        pos, length = section[4:6]
        return data[pos:pos+length]

    strings = body(sections[names])
    text_index, = [i for i, s in enumerate(sections)
                   if strings[s[0]:].split(b"\0", 1)[0] == b".text"]
    if any(s[1] in (4, 9) and s[7] == text_index and s[5] for s in sections):
        raise ValueError("AP code requires relocation")
    text = body(sections[text_index])
    symtab, = [s for s in sections if s[1] == 2]
    names = body(sections[symtab[6]])
    labels = {names[name:].split(b"\0", 1)[0]: value
              for name, _, _, section, value, _ in struct.iter_unpack("<IBBHQQ", body(symtab))
              if section == text_index}
    if (labels[b"N976nA55EntryStart"] != 0 or
            labels[b"N976nA55EntryConfig"] != expected["config_offset"] or
            labels[b"N976nA55EntryEnd"] != len(text) or
            len(text) != expected["stub_bytes"] or
            hashlib.sha256(text).hexdigest() != expected["stub_sha256"]):
        raise ValueError("AP stub content or layout changed")
