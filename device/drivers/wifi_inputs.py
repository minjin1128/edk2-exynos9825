# SPDX-License-Identifier: MIT
"""Rebuild the two private FIX25 inputs from the owner's exact HXJ2 vendor files."""
import hashlib

STA = "bcmdhd_sta.bin_b1"
VARS = "nvram.txt_CS01_semco_b1"
CLM = "bcmdhd_clm.blob"
STOCK = {
    STA: (1297036, "1676f46ce56b96f58dc70de08beaab4ab3362ee6dd751465a8d6a0023c3c54ad"),
    VARS: (13546, "f6b7939223f6ddc6bd49058f55fc4a2514c0ff56109d1e718dc50b0549dc5db4"),
    CLM: (28736, "2a5ef7b19a97d94a0b75e51dedd5195336e4a5441aed8df9cbcf8bb130f6aae1"),
}
GENERATED = {
    "Payload.c": "2f836cb533a84ebc34f9755be2460da9cde6bded2ffaacdb491253bab48fe0b0",
    "RadioClm.c": "df75a088254dc203ee47cf305f94eaa45b39edc04d4ffa299f10296937024a5f",
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def pack_nvram(raw):
    # The final byte is always replaced with a terminator in the original packer.
    entries = bytearray()
    active = comment = False
    for ch in raw[:-1] + b"\0":
        if ch == 13:
            continue
        if ch == 10:
            comment = False
            if not active:
                continue
            active = False
            ch = 0
        else:
            if ch == 35:
                comment = True
            if comment:
                continue
            active = True
        entries.append(ch)
    entries.extend(bytes((-len(entries)) % 4 + 4))
    words = len(entries) // 4
    entries.extend((((words ^ 0xffff) << 16) | words).to_bytes(4, "little"))
    return bytes(entries)


def encode(blob, width, separator):
    alphabet = [f"0x{value:02x}" for value in range(256)]
    for start in range(0, len(blob), width):
        yield separator.join(alphabet[b] for b in blob[start:start + width])


def prepare(folder, dest):
    blobs = {}
    for name, (size, expected) in STOCK.items():
        src = folder / name
        if not src.is_file() or src.is_symlink() or src.stat().st_size != size:
            raise ValueError("Missing or incorrect HXJ2 vendor file " + name)
        blobs[name] = src.read_bytes()
        if digest(blobs[name]) != expected:
            raise ValueError("HXJ2 SHA-256 mismatch for " + name)
    nvram = pack_nvram(blobs[VARS])
    if digest(nvram) != "d82619cdd3e6b4422fedac2cc726ea6f922c9bd52ee597cf788dfacfe593596a":
        raise ValueError("NVRAM encoding mismatch")
    payload = []
    for symbol, data in (("FwSta", blobs[STA]), ("FwVars", nvram)):
        payload.append(f"__declspec(align(4)) const unsigned char {symbol}[{len(data)}] = {{\n")
        payload.extend(line + ",\n" for line in encode(data, 32, ","))
        payload.append("};\n")
    clm = ('#include "RadioStart.h"\nconst RADIO_U8 N976nStockClm[RadioStockClmBytes] = {\n'
           + ",\n".join(encode(blobs[CLM], 16, ", ")) + "\n};\n")
    for name, text in (("Payload.c", "".join(payload)), ("RadioClm.c", clm)):
        data = text.encode("ascii")
        if digest(data) != GENERATED[name]:
            raise ValueError("Unexpected generated source " + name)
        with (dest / name).open("xb") as stream:
            stream.write(data)
