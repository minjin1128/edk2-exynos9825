# SPDX-License-Identifier: GPL-2.0-only
"""Pure CPU fixture. All bus values are symbolic. No MMIO, mapping, or file I/O."""
from struct import pack, pack_into, unpack_from

PAGE = 4096
VA = 0x02000000
BASE = 0x01000000  # A fixture label, unrelated to any board resource.
MAGIC = 0xC0FFEE42
MASK = (1 << 40) - PAGE
TABLES = (1, 3, 5, 7)
DATA = 9
SIZE = 11 * PAGE


def build():
    """Return (TRANSCFG, TRANSTAB, MEMATTR), image. Never accepts a caller's PA."""
    img = bytearray(SIZE)
    for page in range(0, 11, 2):
        start = page * PAGE
        img[start:start + PAGE] = bytes([0xA0 + page]) * PAGE
    for depth, page in enumerate(TABLES):
        start = page * PAGE
        img[start:start + PAGE] = pack('<Q', 2) * 512
        target = BASE + (page + 2) * PAGE
        slot = (VA >> (39 - 9 * depth)) & 511
        flags = 3 if depth < 3 else (1 | (1 << 2) | (3 << 6) | (2 << 8) | (1 << 54))
        pack_into('<Q', img, start + slot * 8, target | flags)
    pack_into('<4I4I4I4I', img, DATA * PAGE, 0, 0, 0, 0, 1 | (2 << 1) | (1 << 16),
              0, 0, 0, VA + 0x100, 0, 6, 0, MAGIC, 0, 0, 0)
    return (0, BASE + PAGE | 7, 0x00888D88), bytes(img)


# Independent, fixed byte layout. No call to the builder, no descriptors from a
# captured device, no pointer derived from a DMA value.
def _expected(done):
    buf = bytearray(45056)
    for off, byte in enumerate((0xA0, 0xA2, 0xA4, 0xA6, 0xA8, 0xAA)):
        at = off * 8192
        buf[at:at + 4096] = bytes([byte]) * 4096
        if off < 4:
            buf[at + 4096:at + 8192] = (b'\x02' + bytes(7)) * 512
    for off, entry in ((0x1000, 0x01003003), (0x3000, 0x01005003),
                       (0x5080, 0x01007003), (0x7000, 0x00400000010092C5)):
        pack_into('<Q', buf, off, entry)
    pack_into('<I', buf, 0x9010, 0x10005)
    pack_into('<Q', buf, 0x9020, 0x02000100)
    pack_into('<I', buf, 0x9028, 6)
    pack_into('<Q', buf, 0x9030, 0xC0FFEE42)
    if done:
        pack_into('<I', buf, 0x9000, 1)
        pack_into('<I', buf, 0x9100, 0xC0FFEE42)
    return bytes(buf)


_EXPECTED = (_expected(False), _expected(True))


def inspect(regs, image, done=False):
    """Compare every byte, including unreachable slots, six guards and padding."""
    return (type(done) is bool and regs == (0, 0x01001007, 0x888D88)
            and type(image) in (bytes, bytearray) and image == _EXPECTED[done])


def walk(regs, image, va, access):
    """Validate one 32-bit access under the fixed policy, returning a byte offset."""
    if (type(va) is not int or not 0 <= va < (1 << 48) or va & 3 or
            access not in ('read', 'write') or len(image) != SIZE):
        return None
    cfg, root, attr = regs
    if cfg != 0 or (root & ~MASK) != 7 or attr != 0x00888D88:
        return None
    page = root & MASK
    for depth, shift in enumerate((39, 30, 21, 12)):
        if page != BASE + (1 + 2 * depth) * PAGE:
            return None
        index = (va >> shift) & 511
        if index != (0, 0, 16, 0)[depth]:
            return None
        off = page - BASE + index * 8
        word, = unpack_from('<Q', image, off)
        page, flags = word & MASK, word & ~MASK
        if depth != 3:
            if flags != 3:
                return None
        else:
            idx = (flags >> 2) & 7
            if (flags & 3 != 1 or flags & ~((1 << 54) | 0x3DF)
                    or not flags & (1 << 54) or (flags >> 6) & 3 != 3
                    or (flags >> 8) & 3 != 2 or idx != 1
                    or (attr >> (idx * 8)) & 255 != 0x8D):
                return None
    if page != BASE + DATA * PAGE:
        return None
    return page - BASE + (va & 4095)


def simulate(regs, image):
    """Use only the fixed 64-byte WRITE_VALUE and a private CPU copy."""
    if not inspect(regs, image):
        return None
    words = []
    for i in range(16):
        offset = walk(regs, image, VA + i * 4, 'read')
        if offset is None:
            return None
        words.append(unpack_from('<I', image, offset)[0])
    addr = words[8] | (words[9] << 32)
    if (words[4] != 0x10005 or addr != VA + 0x100 or words[10] != 6 or
            words[12] != MAGIC or any(words[i] for i in (0,1,2,3,5,6,7,11,13,14,15))):
        return None
    result = walk(regs, image, addr, 'write')
    status = walk(regs, image, VA, 'write')
    if result != 0x9100 or status != 0x9000:
        return None
    copy = bytearray(image)
    pack_into('<I', copy, result, words[12])
    pack_into('<I', copy, status, 1)
    return bytes(copy) if inspect(regs, copy, True) else None
