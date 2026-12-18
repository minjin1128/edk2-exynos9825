# Validation record · 검증 범위

[실기 재현](README.ko.md) · [Build guide](README.md) · [Device history](../docs/PLATFORM.md)

**2026-12-18 · SM-N976N** — 실기 기록과 새 공개 도구 검증은 구분합니다. 과거 6코어 OOBE와 이후 7코어 Windows 진입은 실기에서 관측했습니다. 이번 공개 도구로 새로 만든 조합의 실제 단말 부팅은 검증하지 않았습니다.

## Reproduce the public checks

Use [the Ubuntu dependencies](README.md). These tests create their own data. They never need an ISO, signing key, vendor firmware or phone.

~~~sh
python3 -B -m unittest discover -s device/tests -v
python3 -B device/windows/check.py
python3 -B device/drivers/storage/test_prepare.py
python3 -B device/drivers/build.py --check
python3 -B device/control/check.py --link
python3 -B reproduce.py --sanitize --firmware
~~~

| Test | Acceptance |
| --- | --- |
| Media and layout | 21 tests across synthetic GPT snapshots, 4Kn FAT construction and readback, FAT12 binding, template opt-in, single-member TAR handling, pairing and range checks |
| Windows geometry | 18 asymmetric NTFS boot sector mutations rejected |
| Storage | Six tests. Production C admission checks accept both synthetic volume pairs and reject 80 mutations |
| Windows script boundaries | `device/windows/Test-ServiceBoundary.ps1` exercises three output modes and six rejection cases using mocks |
| Driver staging | Verify the source inventory and G76J resource IDs. Wi-Fi waits for owner-supplied files |
| Firmware | Link both profiles, check the ACPI inputs and validate the linked payloads. Media-free builds deliberately reject a zero NTFS serial and the linker may drop unused tables |

## Private build checks

The following exercises used private inputs. Public CI does not have these files. Rebuilding produces different identifiers, registry hives, debug paths, certificate keys and image hashes. Compare verification results and internal relationships across a run. Do not reuse someone else's package hashes as your volume identity.

- **Windows base.** An ARM64 Windows 11 VM applied the exact [install.wim](profile.json) index 3 to a newly created 4Kn VHDX. BCDBoot and BCDEdit created the KD1 store. A separate Ubuntu hive reader checked both locate descriptors, loader options, no temporary resume binding and serial port settings. Primary and backup NTFS sectors matched.
- **G76J.** An Ubuntu 22.04 x86-64 build with Clang 14 and iASL 20200925 used the freshly exported EFI files and NTFS records. The 1 GiB FAT32 volume passed `fsck.fat -n` and all 113 files compared equal after extraction. The SDI and WIM began at bytes 31,211,520 and 34,381,824. The 53,571-byte DSDT, two copies of the boot manager and embedded FAT12 were present in the 10,137,600-byte FV. The linked ARM64 Image was 10,457,088 bytes. The original d2x template passed the profile check. Both TARs were reopened and their payloads compared.
- **Control.** A separate six-processor reconstruction used archived 23H2 files and reconstructed local input receipts. The 52,394-byte DSDT was retained in the media-bearing FV. SYSTEM and BOOT passed the packaging checks. See [the differences from the original build](control/).
- **WDK.** Windows ARM64, Visual Studio 18, SDK and WDK 10.0.28000.0. The six default projects built against synthetic storage data. A second build used the newly generated SYSTEM and NTFS sectors plus three HXJ2 files. All seven packages passed `InfVerif /w`, ARM64 image checks, developer signing, certificate inspection and SYS/INF catalog membership. The certificate start time was `2026-01-01T00:00:00Z`. No private signing material is published.
- **Offline installation.** The Windows VM serviced a detached copy of the new base with all seven packages and `-G76JTranslation`. The installer checked the offline certificate stores, ACPI driver database, DriverStore and selected boot-start storage service, then reattached the image read-only for CHKDSK and boot sector checks.

## Limits

No firmware, installation media or commands reached a phone in this validation. No WinDbg or on-device test ran. The earlier [six-processor setup and seven-processor observations](../experimental/sec90-windows-23h2/observations.md) do not establish a successful fresh seven-processor OOBE with these rebuilt files. Other Windows releases, alternate templates, physical write/readback, bootloader acceptance, deployment recovery, long-term power behavior and the first GPU memory job remain unqualified. MMU6 provides diagnostics. WDDM acceleration is unavailable.
