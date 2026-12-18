# G76J • SM-N976N firmware

[Reproduction guide](../../docs/REPRODUCE.md) · [Reference hashes](reference.json) · [Windows observations](../../experimental/sec90-windows-23h2/observations.md) · [GPU resources](../../experimental/sec90-mali-g76/EVIDENCE.md)

G76J is the seven-processor Windows research profile with the `N97G0004` ACPI device. It preserves the HETERO2 processor ordering and gives the Mali diagnostic separate control, MMU and job windows. The later firmware diagnostics used a different resource layout. This tree targets the Windows branch of the work.

### Build boundaries

| Part | Public build |
| --- | --- |
| [Platform](N976nPlatformPkg/N976nPlatformPkg.dsc) | EDK II AARCH64 DEBUG CLANGPDB, phone profile, UFS experiment 13, full viewport. The staged G76J platform sources include the build-selected configuration headers. |
| [DSDT](N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl) | Recompile with iASL 20200925. Check signature, length, checksum and exact SHA-256 before using the [original offsets](offsets.h). |
| [PhoneSec](N976nPlatformPkg/Sec/PhoneSec.c) | ARM64 entry, DT admission and platform handoff. The upstream allocation overlay runs only in an isolated Git export. |
| [DXE and BDS](N976nPlatformPkg/Library/PlatformBootManagerLib/PlatformBootManager.c) | Compile the platform and UEFI drivers. Omit the Windows boot manager and boot FAT sections from the temporary [FDF](N976nPlatformPkg/N976nPlatformPkg.fdf). |
| [Volume binding](N976nPlatformPkg/Library/PlatformBootManagerLib/UserdataVolume.inc) | A synthetic zero serial and empty BPB replace the private NTFS input. The production guard rejects zero. Public headers retain reference sizes and validation digests. |
| [Entry and linker](link.py) | Map the newly compiled SEC PE, rebuild the fixup list and CRCs, then link the [G76J entry](entry/) with the shared [layout](../../entry/sec68.ld). Audit ARM64 ELF sections, relocations and both embedded payloads. |

The original hardware workflow composed the G76J BDS change into an existing firmware volume. This recipe performs a clean build of the components and produces a **media-free research ELF**. The original phone images depend on an exact BOOT/SYSTEM/driver combination. Do not flash or package the public outputs.

## Compare builds

Follow [steps 1–3](../../docs/REPRODUCE.md) to install dependencies and initialize the submodules. All commands are relative to the repository root. To verify only ASL and AML, use the following command.

```sh
python3 -B firmware/g76j/build.py --tables-only
```

A reference build needs a Linux machine with an executable `/dev/shm` and a free `/dev/shm/n976n-g76j-phase1` path. Run one reference build at a time. The script creates and removes only its own stage and refuses an existing stage or output directory.

```sh
python3 -B firmware/g76j/build.py --reference --jobs 12 --output build/g76j-a
python3 -B firmware/g76j/build.py --reference --jobs 12 --output build/g76j-b
diff -r build/g76j-a build/g76j-b
diff -u firmware/g76j/reference.json build/g76j-a/report.json
```

The first comparison checks two local builds byte for byte. The second checks their hashes against this publication. A compiler, linker or package change can explain different output. Omit `--reference` to use a unique temporary directory. Embedded debug paths then vary by design.

### Reproduction record • December 18, 2026

Two clean builds on the same x86-64 Ubuntu 22.04.5 environment produced identical bytes for all eight files and the report. The second build used a separate export of the staged public sources and local clones of the pinned dependencies. Both started without compiled BaseTools or a previous build tree. No Windows media or reference disk input was read. Cross-machine byte identity remains untested.

| Input | Reference |
| --- | --- |
| EDK II | [8701585](https://github.com/tianocore/edk2/tree/870158586f14dbf9d57e312ea6ea87141a1b0699) with its exact Brotli, libfdt and MIPI Sys-T gitlinks |
| Clang, LLD, LLVM | Ubuntu `1:14.0.0-1ubuntu1.1` |
| C tools | GCC 11, GNU Make 4.3, Python 3.10, ACPICA `20200925-6` |
| Build variables | `SOURCE_DATE_EPOCH=1795244299`, `PYTHONHASHSEED=0`, `LC_ALL=C` |
| Original G76J DSDT | 53,571 bytes. Full digest verified by [build.py](build.py). |
| Public DXE volume | 10,137,600 bytes. Includes no Windows boot manager or FAT payload. |
| Public linked ELF | 10,529,248 bytes. See [reference.json](reference.json) for all eight SHA-256 digests. |

### Licensing

Keep the [root notice](../../NOTICE), [EDK II terms](../../LICENSES/EDK2.txt), [NTDEV notices](../../LICENSES/NTDEV-NOTICE.txt) and [Mbed TLS terms](N976nPlatformPkg/Library/PlatformBootManagerLib/UpstreamSha256/LICENSE) with these sources. The MIT header in the ASL coexists with a GPL marker at the [channel-zero implementation](N976nPlatformPkg/Library/PlatformBootManagerLib/AcpiBspDsdt.asl#L2152). The PCIe adaptations in [WifiPhy.h](N976nPlatformPkg/Sec/WifiPhy.h) and [WifiLink.c](N976nPlatformPkg/Sec/WifiLink.c) cite the Samsung SM-N976N KOR 12 OSRC kernel. See [GPL v2](../../LICENSES/GPL-2.0.txt). All component notices remain applicable.
