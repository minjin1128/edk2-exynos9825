"""Check the native BCD as registry data, without relying on localized bcdedit display text."""
import hashlib
import re
import struct
from uuid import UUID

from Registry import Registry

def check(ok, why):
    if not ok:
        raise ValueError(why)

BOOTMGR = "{9dea862c-5cdd-4e70-acc1-f32b344d4795}"
MARKER = r"\N976N23H2.ID"


def inspect_store(path, marker, disk_guids=()):
    blob = path.read_bytes()
    check(blob[:4] == b"regf" and 8192 <= len(blob) <= 65536 and len(blob) % 4096 == 0,
          "Complete aligned BCD store")
    check(blob[4:8] == blob[8:12], "Clean registry sequence")
    h = Registry.Registry(str(path))
    objects = {}
    for key in h.open("Objects").subkeys():
        try:
            keys = key.subkey("Elements").subkeys()
        except Registry.RegistryKeyNotFoundException:
            keys = []
        objects[key.name().lower()] = (key.subkey("Description").value("Type").value(),
                                      {int(k.name(), 16): k.value("Element").value() for k in keys})
    manager_type, manager = objects[BOOTMGR]
    check(manager_type == 0x10100002 and manager[0x12000002].lower() == r"\efi\microsoft\boot\bootmgfw.efi",
          "EFI boot manager")
    loader_id = manager[0x23000003].lower()
    loader_type, loader = objects[loader_id]
    check(loader_type == 0x10200003 and loader[0x12000002].lower() == r"\windows\system32\winload.efi"
          and loader[0x22000002].lower() == r"\windows", "Default OS loader")
    check(loader_id in [item.lower() for item in manager[0x24000001]], "Native default in display order")
    start_device = manager[0x11000001]
    check(start_device[:16] == bytes(16) and struct.unpack_from("<I", start_device, 16)[0] == 5,
          "Boot manager on boot volume")
    disks = {}
    for element in (0x11000001, 0x21000001):
        d = loader[element]
        check(len(d) >= 46 and len(d) % 2 == 0 and d[:16] == bytes(16), "Locate additional options")
        dev_type, reserved, length, reserved2, locate_type, parent, flags = struct.unpack_from("<7I", d, 16)
        check((dev_type, reserved, length, reserved2, locate_type, parent, flags) ==
              (8, 0, len(d)-16, 0, 1, 0, 0), "Native locate device descriptor")
        text = d[44:].decode("utf-16-le")
        check(text == marker + "\0", "Exact marker-bound native boot device")
        disks[f"{element:08x}"] = {"device_type": dev_type, "locate_type": locate_type, "path": text[:-1]}
    check(loader[0x16000049] == b"\x01" and loader.get(0x16000048, b"\x00") == b"\x00",
          "Development test-signing enabled, integrity checks active")
    check(0x25000061 not in loader and loader.get(0x26000060, b"\x00") == b"\x00",
          "No explicit core-count cap")
    debug = loader.get(0x260000a0, b"\0")
    check(debug in (b"\0", b"\1"), "Bad debugger flag")
    if debug == b"\1":
        fields = objects["{4636856e-540f-4170-a130-a84776f4c654}"][1]
        check([int.from_bytes(fields[k], "little") for k in (0x15000011, 0x15000013, 0x15000014)]
              == [0, 1, 115200], "Unexpected serial debugger configuration")
    visited = set()
    def inherited(guid):
        if guid in visited:
            return
        visited.add(guid)
        _, fields = objects[guid]
        check(0x25000061 not in fields and fields.get(0x26000060, b"\x00") == b"\x00"
              and fields.get(0x16000048, b"\x00") == b"\x00", "Inherited limits or disabled integrity")
        for item in fields.get(0x14000006, []):
            if item:
                inherited(item.lower())
    inherited(loader_id)
    related = {"loader_resume": loader.get(0x23000003), "manager_resume": manager.get(0x23000006),
               "loader_recovery": [x for x in loader.get(0x14000008, []) if x]}
    other_devices, foreign = [], []
    tokens = [UUID(str(g).strip("{}")).bytes_le for g in disk_guids]
    for name, (_, fields) in objects.items():
        for elem, value in fields.items():
            if (elem >> 24) & 15 != 1 or not isinstance(value, bytes) or len(value) < 28:
                continue
            desc = {"object": name, "element": f"{elem:08x}", "type": struct.unpack_from("<I", value, 16)[0]}
            other_devices.append(desc)
            if any(token in value for token in tokens) or re.search(r'(?i)(?:[A-Z]:\\|\\Device\\HarddiskVolume)',
                                                                   value.decode("utf-16le", errors="ignore")):
                foreign.append(desc)
    return {"sha256": hashlib.sha256(blob).hexdigest(), "bytes": len(blob), "manager": BOOTMGR,
            "default_loader": loader_id, "loader_path": loader[0x12000002], "systemroot": loader[0x22000002],
            "locale": loader.get(0x12000005), "devices": disks, "loader_testsigning": True,
            "integrity_checks": True, "numproc_absent": True, "inherited_checked": sorted(visited),
            "resume_recovery_links": related, "device_elements": other_devices, "matched_vm_devices": foreign,
            "serial_kd": debug == b"\1"}
